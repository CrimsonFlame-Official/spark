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
    run_script_impl(js, -1);
}

void SparkRuntime::run_script_impl(const std::string& js, int max_pump_iters) {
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
    pump(max_pump_iters);
}

void SparkRuntime::collect_script_text(const std::shared_ptr<ignite::Node>& node,
                                       std::string& out) {
    if (node->type() == ignite::NodeType::Element) {
        auto* el = static_cast<ignite::ElementNode*>(node.get());
        // Inline scripts only; external src= scripts are not fetched.
        if (el->tag_name() == "script" && !el->has_attribute("src")) {
            for (auto& c : node->children()) {
                if (c->type() == ignite::NodeType::Text)
                    out += static_cast<ignite::TextNode*>(c.get())->content();
            }
            out += "\n";
        }
    }
    for (auto& c : node->children()) collect_script_text(c, out);
}

void SparkRuntime::run_page_scripts(int max_pump_iters) {
    if (!document_) return;
    std::string js;
    collect_script_text(document_, js);
    if (js.find_first_not_of(" \t\r\n") == std::string::npos) return;
    try {
        run_script_impl(js, max_pump_iters);
    } catch (...) {
        // A bad page script must not take down the page render.
    }
}

bool SparkRuntime::find_title_text(const std::shared_ptr<ignite::Node>& node,
                                   std::string& out) const {
    if (node->type() == ignite::NodeType::Element) {
        auto* el = static_cast<ignite::ElementNode*>(node.get());
        if (el->tag_name() == "title") {
            for (auto& c : node->children()) {
                if (c->type() == ignite::NodeType::Text)
                    out += static_cast<ignite::TextNode*>(c.get())->content();
            }
            return true;
        }
    }
    for (auto& c : node->children()) {
        if (find_title_text(c, out)) return true;
    }
    return false;
}

std::string SparkRuntime::page_title() const {
    std::string title;
    if (document_) find_title_text(document_, title);
    // Trim surrounding whitespace/newlines.
    size_t b = title.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = title.find_last_not_of(" \t\r\n");
    return title.substr(b, e - b + 1);
}

void SparkRuntime::pump(int max_iterations) {
    // Unified event loop turn: macrotasks -> microtasks -> reflow/repaint.
    // max_iterations < 0 means unbounded (previous behavior).
    if (max_iterations < 0) {
        while (loop_.pump_once()) {
            if (bindings_.dirty()) render();
        }
    } else {
        for (int i = 0; i < max_iterations && loop_.pump_once(); ++i) {
            if (bindings_.dirty()) render();
        }
    }
    if (bindings_.dirty()) render();
}

const std::vector<ignite::PaintCommand>& SparkRuntime::render() {
    layout_root_ = ignite::build_layout_tree(document_, rules_);
    ignite::reflow(layout_root_, viewport_w_, viewport_h_);
    last_paint_ = ignite::paint(layout_root_);
    bindings_.clear_dirty();
    return last_paint_;
}

std::string SparkRuntime::dom_debug() const {
    return document_ ? document_->debug_string() : "(no document)";
}

} // namespace spark
