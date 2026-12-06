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

namespace {

bool hit_test_node(const std::shared_ptr<ignite::LayoutNode>& n, double acc_x,
                   double px, double py, SparkRuntime::HitResult& out) {
    double abs_x = acc_x + n->box.x;
    double child_acc_x = abs_x + n->box.border_l + n->box.pad_l;
    for (auto& c : n->children) {
        if (hit_test_node(c, child_acc_x, px, py, out)) return true;
    }
    double bw = n->box.border_box_w(), bh = n->box.border_box_h();
    if (px < abs_x || px >= abs_x + bw || py < n->box.y ||
        py >= n->box.y + bh)
        return false;
    if (!n->dom_node || n->dom_node->type() != ignite::NodeType::Element)
        return false;
    auto* el = static_cast<ignite::ElementNode*>(n->dom_node.get());
    std::string tag = el->tag_name();
    if (tag != "input" && tag != "button") return false;
    out.found = true;
    out.element = n->dom_node;
    if (tag == "button") {
        out.kind = "button";
    } else {
        std::string type = el->get_attribute("type");
        if (type.empty()) type = "text";
        out.input_type = type;
        if (type == "submit" || type == "button" || type == "reset" ||
            type == "image")
            out.kind = "submit";
        else
            out.kind = "text";
    }
    out.input_name = el->get_attribute("name");
    out.input_value = el->get_attribute("value");
    return true;
}

void collect_form_fields(const std::shared_ptr<ignite::Node>& node,
                         const std::shared_ptr<ignite::Node>& clicked,
                         std::vector<std::pair<std::string, std::string>>& out) {
    if (node->type() == ignite::NodeType::Element) {
        auto* el = static_cast<ignite::ElementNode*>(node.get());
        std::string tag = el->tag_name();
        if (tag == "input" || tag == "button" || tag == "textarea") {
            std::string name = el->get_attribute("name");
            if (!name.empty()) {
                bool include = false;
                std::string value;
                if (tag == "textarea") {
                    include = true;
                    for (auto& c : node->children()) {
                        if (c->type() == ignite::NodeType::Text)
                            value += static_cast<ignite::TextNode*>(c.get())
                                         ->content();
                    }
                } else if (tag == "button") {
                    // Only the clicked button submits its name=value.
                    include = (node == clicked);
                    value = el->get_attribute("value");
                } else {
                    std::string type = el->get_attribute("type");
                    if (type.empty()) type = "text";
                    if (type == "submit" || type == "button" ||
                        type == "reset" || type == "image") {
                        include = (node == clicked);
                        value = el->get_attribute("value");
                    } else if (type == "checkbox" || type == "radio") {
                        include = !el->get_attribute("checked").empty();
                        value = el->get_attribute("value");
                        if (value.empty()) value = "on";
                    } else {
                        include = true;
                        value = el->get_attribute("value");
                    }
                }
                if (include) out.push_back({name, value});
            }
        }
    }
    for (auto& c : node->children()) collect_form_fields(c, clicked, out);
}

} // namespace

SparkRuntime::HitResult SparkRuntime::hit_test(double x, double y) const {
    HitResult out;
    if (layout_root_) hit_test_node(layout_root_, 0.0, x, y, out);
    return out;
}

namespace {

bool find_element_rect(const std::shared_ptr<ignite::LayoutNode>& n,
                       double acc_x,
                       const std::shared_ptr<ignite::Node>& el, double& x,
                       double& y, double& w, double& h) {
    double abs_x = acc_x + n->box.x;
    if (n->dom_node == el) {
        x = abs_x;
        y = n->box.y;
        w = n->box.border_box_w();
        h = n->box.border_box_h();
        return true;
    }
    double child_acc_x = abs_x + n->box.border_l + n->box.pad_l;
    for (auto& c : n->children) {
        if (find_element_rect(c, child_acc_x, el, x, y, w, h)) return true;
    }
    return false;
}

} // namespace

bool SparkRuntime::element_rect(const std::shared_ptr<ignite::Node>& el,
                                double& x, double& y, double& w,
                                double& h) const {
    if (!layout_root_ || !el) return false;
    return find_element_rect(layout_root_, 0.0, el, x, y, w, h);
}

void SparkRuntime::set_input_value(const std::shared_ptr<ignite::Node>& el,
                                   const std::string& value) {
    if (!el || el->type() != ignite::NodeType::Element) return;
    auto* element = static_cast<ignite::ElementNode*>(el.get());
    if (element->tag_name() != "input") return;
    element->set_attribute("value", value);
    render();
}

SparkRuntime::FormData SparkRuntime::form_data(
    const std::shared_ptr<ignite::Node>& el) const {
    FormData out;
    if (!el) return out;
    // Walk up to the enclosing <form>.
    std::shared_ptr<ignite::Node> form;
    for (auto p = el->parent(); p; p = p->parent()) {
        if (p->type() == ignite::NodeType::Element &&
            static_cast<ignite::ElementNode*>(p.get())->tag_name() == "form") {
            form = p;
            break;
        }
    }
    if (!form) return out;
    out.has_form = true;
    auto* fel = static_cast<ignite::ElementNode*>(form.get());
    out.action = fel->get_attribute("action");
    out.method = fel->get_attribute("method");
    if (out.method.empty()) out.method = "get";
    collect_form_fields(form, el, out.fields);
    return out;
}

std::string SparkRuntime::dom_debug() const {
    return document_ ? document_->debug_string() : "(no document)";
}

} // namespace spark
