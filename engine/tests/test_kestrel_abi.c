/* Kestrel ABI: node and app handles round-trip, DOM and JS ids are refused once stale,
 * and destroying a DOM releases the JS objects it owns. */
#include "kui/kui.h"
#include "kui/kui_kestrel.h"

#include <stdio.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void) {
    double app = kk_app_create("kestrel abi", 320.0, 240.0, (double)KUI_APP_HEADLESS);
    CHECK(app != 0.0);

    kk_frame_begin(app);
    double node = kk_node(app, 0.0, 0.0, "probe");
    CHECK(node != 0.0);
    CHECK(kk_node_find(app, "probe") == node);
    kk_frame_end(app);

    double dom = kk_dom_create();
    CHECK(dom != 0.0);
    double element = kk_dom_element(dom, "div");
    CHECK(element != 0.0);
    CHECK(kk_dom_set_attribute(dom, element, "id", "probe"));
    double js = kk_js_create(dom);
    CHECK(js != 0.0);

    kk_dom_destroy(dom);
    CHECK(kk_dom_element(dom, "div") == 0.0);
    CHECK(!kk_dom_set_attribute(dom, element, "id", "stale"));
    CHECK(!kk_js_eval_simple(js, "1"));
    kk_js_destroy(js);

    double next = kk_dom_create();
    CHECK(next != 0.0 && next != dom);
    kk_dom_destroy(next);

    kk_app_destroy(app);
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    return 0;
}
