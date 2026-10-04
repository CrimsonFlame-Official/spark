// SparkRuntime implementation.
#include "spark.h"

#include "compiler.h"
#include "layout.h"
#include "lexer.h"
#include "parser.h"
#include "tokenizer.h"

namespace spark {

SparkRuntime::SparkRuntime() {
    bindings_.set_event_loop(&loop_);
}

void SparkRuntime::collect_style_text(const std::shared_ptr<ignite::Node>& node,
                                      std::string& out) {
    if (node->type() == ignite::NodeType::Element) {
        auto* el = static_cast<ignite::ElementNode*>(node.get());
        if (el->tag_name() == "style") {
            for (auto& c : node->children()) {
                if (c->type() == ignite::NodeType::Text)
                    out += static_cast<ignite::TextNode*>(c.get())->content();
            }
        }
    }
    for (auto& c : node->children()) collect_style_text(c, out);
}

void SparkRuntime::load_html(const std::string& html) {
    ignite::Tokenizer tok(html);
    document_ = ignite::build_dom(tok);
    bindings_.set_document(document_);

    std::string css;
    collect_style_text(document_, css);
    rules_ = ignite::css::parse_stylesheet(css);

    render(); // first layout + paint
}

void SparkRuntime::run_script(const std::string& js) {
    charcoal1::Lexer lexer(js);
    charcoal1::Parser parser(lexer.tokenize_all());
    auto ast = parser.parse_program();

    charcoal1::Compiler compiler;
    bindings_.register_compiler_natives(compiler);
    program_ = std::make_unique<charcoal1::Program>(compiler.compile(ast));

    vm_ = std::make_unique<charcoal1::VM>(*program_);
    bindings_.register_vm_natives(*vm_);

    vm_->run();
    if (bindings_.dirty()) render();
    pump();
}

void SparkRuntime::pump() {
    // Unified event loop turn: macrotasks -> microtasks -> reflow/repaint.
    while (loop_.pump_once()) {
        if (bindings_.dirty()) render();
    }
    if (bindings_.dirty()) render();
}

const std::vector<ignite::PaintCommand>& SparkRuntime::render() {
    layout_root_ = ignite::build_layout_tree(document_, rules_);
    ignite::reflow(layout_root_, viewport_w_);
    last_paint_ = ignite::paint(layout_root_);
    bindings_.clear_dirty();
    return last_paint_;
}

std::string SparkRuntime::dom_debug() const {
    return document_ ? document_->debug_string() : "(no document)";
}

} // namespace spark
