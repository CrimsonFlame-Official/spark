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

    // Finds every inline <script> in the loaded page, concatenates their
    // text, and runs it as one script. The event-loop pump is capped so a
    // pathological page can't hang the UI. A failing page script never
    // throws: the page still renders.
    void run_page_scripts(int max_pump_iters = 10000);

    // The page's <title> text, or "" when the page has none.
    std::string page_title() const;

    // Re-runs Ignite reflow + paint; clears the DOM dirty flag.
    const std::vector<ignite::PaintCommand>& render();

    const std::vector<ignite::PaintCommand>& last_paint() const { return last_paint_; }
    std::string dom_debug() const;
    DOMBindings& bindings() { return bindings_; }

    // Form interaction (for the browser UI): what input/button is at a
    // point in layout coordinates (x relative to the page, y absolute).
    struct HitResult {
        bool found = false;
        std::shared_ptr<ignite::Node> element; // the <input> or <button>
        std::string kind;  // "text" (text-like input), "submit", "button"
        std::string input_type;
        std::string input_name;
        std::string input_value;
    };
    HitResult hit_test(double x, double y) const;

    // The border-box rect of a DOM element in the current layout
    // (x relative to the page, y absolute). False when the element is not
    // laid out (e.g. after a navigation).
    bool element_rect(const std::shared_ptr<ignite::Node>& el, double& x,
                      double& y, double& w, double& h) const;

    // Sets an <input>'s value attribute and re-renders the page.
    void set_input_value(const std::shared_ptr<ignite::Node>& el,
                         const std::string& value);

    // The enclosing form of an element (walk up the DOM): its raw action,
    // method, and every submittable name=value field (hidden inputs,
    // text inputs, the clicked submit when named). The browser resolves
    // the action against the page URL and builds the GET target.
    struct FormData {
        bool has_form = false;
        std::string action;
        std::string method; // "get" (default) or "post"
        std::vector<std::pair<std::string, std::string>> fields;
    };
    FormData form_data(const std::shared_ptr<ignite::Node>& el) const;

    void set_viewport_width(double w) { viewport_w_ = w; }
    void set_viewport_size(double w, double h) {
        viewport_w_ = w;
        viewport_h_ = h;
    }

private:
    void pump(int max_iterations);
    void run_script_impl(const std::string& js, int max_pump_iters);
    void collect_style_text(const std::shared_ptr<ignite::Node>& node, std::string& out);
    void collect_script_text(const std::shared_ptr<ignite::Node>& node, std::string& out);
    bool find_title_text(const std::shared_ptr<ignite::Node>& node, std::string& out) const;

    DOMBindings bindings_;
    EventLoop loop_;
    std::shared_ptr<ignite::DocumentNode> document_;
    std::vector<ignite::css::Rule> rules_;
    std::shared_ptr<ignite::LayoutNode> layout_root_;
    std::vector<ignite::PaintCommand> last_paint_;
    double viewport_w_ = 1024.0;
    double viewport_h_ = 600.0;

    // The program/VM outlive run_script() so timer callbacks can invoke
    // script functions during pump().
    std::unique_ptr<charcoal1::Program> program_;
    std::unique_ptr<charcoal1::VM> vm_;
};

} // namespace spark
