// Spark demo: load a page, run a script that mutates the DOM (including a
// setTimeout callback), and show the paint output changing.
#include <iostream>
#include <string>

#include "paint.h"
#include "spark.h"

static void print_paint(const std::vector<ignite::PaintCommand>& cmds) {
    for (auto& c : cmds) {
        std::cout << "  "
                  << (c.type == ignite::PaintCmdType::FillRect ? "FillRect" : "DrawText")
                  << " '" << (c.text.size() > 28 ? c.text.substr(0, 28) + "..." : c.text)
                  << "' color=" << c.color << " y=" << c.y << "\n";
    }
}

int main() {
    spark::SparkRuntime spark;

    spark.load_html(R"(
<html><head><style>
#app { background-color: #eef; padding: 8px; }
.msg { color: #336699; }
</style></head>
<body>
<div id="app"><p class="msg">before script</p></div>
</body></html>)");

    std::cout << "=== initial paint (" << spark.last_paint().size() << " cmds) ===\n";
    print_paint(spark.last_paint());

    spark.run_script(
        "let app = getElementById(\"app\");"
        "setTextContent(app, \"script was here\");"
        "let extra = createElement(\"p\");"
        "setTextContent(extra, \"appended by js\");"
        "appendChild(app, extra);"
        "queueMicrotask(\"micro\");"
        "setTimeout(\"later\", 50);"
        "function micro() { print(\"microtask ran\"); }"
        "function later() {"
        "  setTextContent(getElementById(\"app\"), \"timer fired\");"
        "  print(\"timeout ran\");"
        "}");

    std::cout << "\n=== paint after script + event loop (" << spark.last_paint().size()
              << " cmds) ===\n";
    print_paint(spark.last_paint());
    return 0;
}
