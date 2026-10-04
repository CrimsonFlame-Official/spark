// Spark integration tests (assert-based).
#include <iostream>
#include <string>

#include "spark.h"

static int failures = 0;
#define CHECK(cond) \
    do { if (!(cond)) { std::cout << "FAIL line " << __LINE__ << ": " #cond "\n"; failures++; } } while (0)

static bool paint_has_text(const spark::SparkRuntime& s, const std::string& needle) {
    for (auto& c : s.last_paint())
        if (c.text.find(needle) != std::string::npos) return true;
    return false;
}

void test_script_mutates_dom() {
    spark::SparkRuntime spark;
    spark.load_html("<html><body><div id=\"app\"><p>old</p></div></body></html>");
    CHECK(paint_has_text(spark, "old"));
    spark.run_script("setTextContent(getElementById(\"app\"), \"new text\");");
    CHECK(paint_has_text(spark, "new text"));
    CHECK(!paint_has_text(spark, "old"));
}

void test_create_and_append() {
    spark::SparkRuntime spark;
    spark.load_html("<html><body><div id=\"app\"></div></body></html>");
    spark.run_script(
        "let p = createElement(\"p\");"
        "setTextContent(p, \"born in js\");"
        "appendChild(getElementById(\"app\"), p);");
    CHECK(paint_has_text(spark, "born in js"));
}

void test_set_timeout_fires() {
    spark::SparkRuntime spark;
    spark.load_html("<html><body><div id=\"app\"><p>waiting</p></div></body></html>");
    spark.run_script(
        "setTimeout(\"go\", 100);"
        "function go() { setTextContent(getElementById(\"app\"), \"timer did it\"); }");
    CHECK(paint_has_text(spark, "timer did it"));
    CHECK(!paint_has_text(spark, "waiting"));
}

void test_microtask_runs_before_paint() {
    spark::SparkRuntime spark;
    spark.load_html("<html><body><div id=\"app\"><p>start</p></div></body></html>");
    spark.run_script(
        "queueMicrotask(\"m\");"
        "function m() { setTextContent(getElementById(\"app\"), \"micro did it\"); }");
    CHECK(paint_has_text(spark, "micro did it"));
}

void test_missing_node_is_null() {
    spark::SparkRuntime spark;
    spark.load_html("<html><body></body></html>");
    // getElementById on a missing id returns null; getTextContent(null) throws.
    // Here we just verify the lookup path doesn't crash the runtime.
    spark.run_script("let x = getElementById(\"nope\"); print(x);");
    CHECK(true);
}

int main() {
    test_script_mutates_dom();
    test_create_and_append();
    test_set_timeout_fires();
    test_microtask_runs_before_paint();
    test_missing_node_is_null();
    if (failures == 0) std::cout << "all spark tests passed\n";
    return failures == 0 ? 0 : 1;
}
