#pragma once
// SparkRuntime: the unified Spark container.
// Loads HTML (+ <style> CSS), runs Charcoal1 scripts against the DOM through
// the host object bridge, pumps the unified event loop, and produces Ignite
// paint commands.

#include <memory>
#include <string>
#include <vector>

#include "bindings.h"
#include "css.h"
#include "dom.h"
#include "event_loop.h"
#include "paint.h"
#include "vm.h"

namespace spark {

class SparkRuntime {
public:
    SparkRuntime();

    // Parses HTML, extracts <style> CSS, builds the DOM, does first layout.
    void load_html(const std::string& html);

    // Compiles + runs a script with the DOM bindings registered, then pumps
    // the event loop until all timers/microtasks are done.
    void run_script(const std::string& js);

    // Re-runs Ignite reflow + paint; clears the DOM dirty flag.
    const std::vector<ignite::PaintCommand>& render();

    const std::vector<ignite::PaintCommand>& last_paint() const { return last_paint_; }
    std::string dom_debug() const;
    DOMBindings& bindings() { return bindings_; }

    void set_viewport_width(double w) { viewport_w_ = w; }

private:
    void pump();
    void collect_style_text(const std::shared_ptr<ignite::Node>& node, std::string& out);

    DOMBindings bindings_;
    EventLoop loop_;
    std::shared_ptr<ignite::DocumentNode> document_;
    std::vector<ignite::css::Rule> rules_;
    std::shared_ptr<ignite::LayoutNode> layout_root_;
    std::vector<ignite::PaintCommand> last_paint_;
    double viewport_w_ = 1024.0;

    // The program/VM outlive run_script() so timer callbacks can invoke
    // script functions during pump().
    std::unique_ptr<charcoal1::Program> program_;
    std::unique_ptr<charcoal1::VM> vm_;
};

} // namespace spark
