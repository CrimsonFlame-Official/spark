#pragma once
// Spark host object bridge: Charcoal1 scripts manipulate the Ignite DOM through
// native host functions. DOM nodes cross into script-land as HostObject
// values (raw pointers; ownership stays with the DOM tree / this bridge).
//
// v0 API (flat functions; property accessors are on the roadmap):
//   getElementById(id)            -> node | null
//   createElement(tag)            -> node
//   appendChild(parent, child)    -> child
//   setTextContent(el, text)      -> null   (marks DOM dirty)
//   getTextContent(el)            -> string
//   setAttribute(el, name, value) -> null   (marks DOM dirty)
//   setTimeout(fnName, ms)        -> timer id
//   queueMicrotask(fnName)        -> null

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "compiler.h"
#include "dom.h"
#include "vm.h"

namespace spark {

class EventLoop;

class DOMBindings {
public:
    DOMBindings();

    void set_document(std::shared_ptr<ignite::DocumentNode> doc);
    void set_event_loop(EventLoop* loop) { loop_ = loop; }

    void register_compiler_natives(charcoal1::Compiler& compiler);
    void register_vm_natives(charcoal1::VM& vm);

    bool dirty() const { return dirty_; }
    void mark_dirty() { dirty_ = true; }
    void clear_dirty() { dirty_ = false; }

private:
    static ignite::Node* require_node(const charcoal1::Value& v);
    static std::string require_string(const charcoal1::Value& v);
    static double require_number(const charcoal1::Value& v);

    std::shared_ptr<ignite::Node> find_by_id(const std::shared_ptr<ignite::Node>& root,
                                             const std::string& id);
    std::string text_content(ignite::Node* node);

    charcoal1::Value native_get_element_by_id(charcoal1::VM& vm,
                                              const std::vector<charcoal1::Value>& args);
    charcoal1::Value native_create_element(charcoal1::VM& vm,
                                            const std::vector<charcoal1::Value>& args);
    charcoal1::Value native_append_child(charcoal1::VM& vm,
                                         const std::vector<charcoal1::Value>& args);
    charcoal1::Value native_set_text_content(charcoal1::VM& vm,
                                              const std::vector<charcoal1::Value>& args);
    charcoal1::Value native_get_text_content(charcoal1::VM& vm,
                                              const std::vector<charcoal1::Value>& args);
    charcoal1::Value native_set_attribute(charcoal1::VM& vm,
                                           const std::vector<charcoal1::Value>& args);
    charcoal1::Value native_set_timeout(charcoal1::VM& vm,
                                        const std::vector<charcoal1::Value>& args);
    charcoal1::Value native_queue_microtask(charcoal1::VM& vm,
                                             const std::vector<charcoal1::Value>& args);

    std::shared_ptr<ignite::DocumentNode> document_;
    // Nodes created via createElement but not yet attached to the tree.
    std::vector<std::shared_ptr<ignite::Node>> owned_nodes_;
    // Raw pointer -> owning shared_ptr, so appendChild can re-share ownership.
    std::map<void*, std::shared_ptr<ignite::Node>> node_table_;
    EventLoop* loop_ = nullptr;
    bool dirty_ = false;
};

} // namespace spark
