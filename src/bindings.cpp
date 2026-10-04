// Spark host object bridge implementation.
#include "bindings.h"

#include <stdexcept>

#include "event_loop.h"
#include "gc.h"

namespace spark {

DOMBindings::DOMBindings() = default;

void DOMBindings::set_document(std::shared_ptr<ignite::DocumentNode> doc) {
    document_ = std::move(doc);
    owned_nodes_.clear();
    node_table_.clear();
    dirty_ = true; // fresh document needs its first layout
}

void DOMBindings::register_compiler_natives(charcoal1::Compiler& compiler) {
    compiler.register_native("getElementById");
    compiler.register_native("createElement");
    compiler.register_native("appendChild");
    compiler.register_native("setTextContent");
    compiler.register_native("getTextContent");
    compiler.register_native("setAttribute");
    compiler.register_native("setTimeout");
    compiler.register_native("queueMicrotask");
}

void DOMBindings::register_vm_natives(charcoal1::VM& vm) {
    using charcoal1::VM;
    using Args = const std::vector<charcoal1::Value>&;
    vm.register_native("getElementById",
                       [this](VM& v, Args a) { return native_get_element_by_id(v, a); });
    vm.register_native("createElement",
                       [this](VM& v, Args a) { return native_create_element(v, a); });
    vm.register_native("appendChild",
                       [this](VM& v, Args a) { return native_append_child(v, a); });
    vm.register_native("setTextContent",
                       [this](VM& v, Args a) { return native_set_text_content(v, a); });
    vm.register_native("getTextContent",
                       [this](VM& v, Args a) { return native_get_text_content(v, a); });
    vm.register_native("setAttribute",
                       [this](VM& v, Args a) { return native_set_attribute(v, a); });
    vm.register_native("setTimeout",
                       [this](VM& v, Args a) { return native_set_timeout(v, a); });
    vm.register_native("queueMicrotask",
                       [this](VM& v, Args a) { return native_queue_microtask(v, a); });
}

ignite::Node* DOMBindings::require_node(const charcoal1::Value& v) {
    if (v.type != charcoal1::Value::Type::HostObject || !v.host)
        throw std::runtime_error("binding: expected a DOM node");
    return static_cast<ignite::Node*>(v.host);
}

std::string DOMBindings::require_string(const charcoal1::Value& v) {
    using charcoal1::Value;
    if (v.type == Value::Type::Object && v.object) {
        if (auto* s = dynamic_cast<charcoal1::GcString*>(v.object)) return s->value;
    }
    throw std::runtime_error("binding: expected a string");
}

double DOMBindings::require_number(const charcoal1::Value& v) {
    using charcoal1::Value;
    if (v.type == Value::Type::Number || v.type == Value::Type::Bool) return v.number;
    throw std::runtime_error("binding: expected a number");
}

std::shared_ptr<ignite::Node> DOMBindings::find_by_id(
    const std::shared_ptr<ignite::Node>& root, const std::string& id) {
    if (root->type() == ignite::NodeType::Element) {
        auto* el = static_cast<ignite::ElementNode*>(root.get());
        if (el->get_attribute("id") == id) return root;
    }
    for (auto& c : root->children()) {
        auto found = find_by_id(c, id);
        if (found) return found;
    }
    return nullptr;
}

std::string DOMBindings::text_content(ignite::Node* node) {
    std::string out;
    if (node->type() == ignite::NodeType::Text)
        out += static_cast<ignite::TextNode*>(node)->content();
    for (auto& c : node->children()) out += text_content(c.get());
    return out;
}

charcoal1::Value DOMBindings::native_get_element_by_id(
    charcoal1::VM&, const std::vector<charcoal1::Value>& args) {
    std::string id = require_string(args.at(0));
    auto found = find_by_id(document_, id);
    if (!found) return charcoal1::Value::null();
    node_table_[found.get()] = found;
    return charcoal1::Value::host_object(found.get());
}

charcoal1::Value DOMBindings::native_create_element(
    charcoal1::VM&, const std::vector<charcoal1::Value>& args) {
    std::string tag = require_string(args.at(0));
    auto el = std::make_shared<ignite::ElementNode>(tag);
    owned_nodes_.push_back(el);
    node_table_[el.get()] = el;
    return charcoal1::Value::host_object(el.get());
}

charcoal1::Value DOMBindings::native_append_child(
    charcoal1::VM&, const std::vector<charcoal1::Value>& args) {
    ignite::Node* parent = require_node(args.at(0));
    ignite::Node* child = require_node(args.at(1));
    auto it = node_table_.find(child);
    if (it == node_table_.end())
        throw std::runtime_error("binding: unknown child node");
    parent->append_child(it->second);
    mark_dirty();
    return charcoal1::Value::host_object(child);
}

charcoal1::Value DOMBindings::native_set_text_content(
    charcoal1::VM&, const std::vector<charcoal1::Value>& args) {
    ignite::Node* el = require_node(args.at(0));
    std::string text = require_string(args.at(1));
    el->clear_children();
    el->append_child(std::make_shared<ignite::TextNode>(text));
    mark_dirty();
    return charcoal1::Value::null();
}

charcoal1::Value DOMBindings::native_get_text_content(
    charcoal1::VM& vm, const std::vector<charcoal1::Value>& args) {
    ignite::Node* el = require_node(args.at(0));
    std::string text = text_content(el);
    // Strings cross back into script-land on the Charcoal1 GC heap. The VM
    // pushes the return value onto its stack, and the stack is a GC root at
    // every safe point, so this is collected correctly.
    return charcoal1::Value::str(vm.heap().allocate<charcoal1::GcString>(text));
}

charcoal1::Value DOMBindings::native_set_attribute(
    charcoal1::VM&, const std::vector<charcoal1::Value>& args) {
    ignite::Node* node = require_node(args.at(0));
    if (node->type() != ignite::NodeType::Element)
        throw std::runtime_error("binding: setAttribute needs an element");
    auto* el = static_cast<ignite::ElementNode*>(node);
    el->set_attribute(require_string(args.at(1)), require_string(args.at(2)));
    mark_dirty();
    return charcoal1::Value::null();
}

charcoal1::Value DOMBindings::native_set_timeout(
    charcoal1::VM& vm, const std::vector<charcoal1::Value>& args) {
    std::string fn = require_string(args.at(0));
    double ms = require_number(args.at(1));
    if (!loop_) throw std::runtime_error("binding: no event loop attached");
    uint64_t id = loop_->set_timeout(ms, [&vm, fn]() { vm.call_function(fn, {}); });
    return charcoal1::Value::num(static_cast<double>(id));
}

charcoal1::Value DOMBindings::native_queue_microtask(
    charcoal1::VM& vm, const std::vector<charcoal1::Value>& args) {
    std::string fn = require_string(args.at(0));
    if (!loop_) throw std::runtime_error("binding: no event loop attached");
    loop_->queue_microtask([&vm, fn]() { vm.call_function(fn, {}); });
    return charcoal1::Value::null();
}

} // namespace spark
