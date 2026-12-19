#include "internal.h"
#include "kui/kui.h"
#include "kui/kui_dom.h"
#include "kui/kui_js.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static const char *record_tooltip(KuiApp app, const char *key) {
    KuiAppRec *record = kui_internal_app(app);
    for (int i = 0; i < record->node_count; i++) {
        if (record->nodes[i].used && strcmp(record->nodes[i].key, key) == 0) return record->nodes[i].tooltip;
    }
    return "";
}

static const char *node_text(KuiApp app, const char *key) {
    KuiAppRec *record = kui_internal_app(app);
    for (int i = 0; i < record->node_count; i++) {
        if (record->nodes[i].used && strcmp(record->nodes[i].key, key) == 0) return record->nodes[i].text;
    }
    return "";
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiDom *dom = kui_dom_create();
    KuiDomNode *span = kui_dom_element(dom, "span");
    kui_dom_set_attribute(dom, span, "id", "count");
    kui_dom_set_text(dom, span, "0");
    KuiJs *js = kui_js_create(dom);
    CHECK(js != NULL);
    char error[128];
    CHECK(kui_js_eval(js, "document.querySelector('#count').textContent = '42'", "bind.js", error, sizeof(error)));

    KuiApp app = kui_app_create("binding", 320, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    CHECK(kui_node_bind_dom_text(app, "count", span));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "display", 0));
    CHECK(kui_dom_add_rule(dom, ".base", "width", "100px"));
    CHECK(kui_dom_add_rule(dom, ".wide", "width", "200px"));
    CHECK(kui_js_eval(js, "document.querySelector('#count').classList.add('base')", "bind.js", error, sizeof(error)));
    CHECK(kui_node_bind_dom_style_transition(app, dom, "count", span, "width", KUI_PROP_WIDTH, 100.0, KUI_EASE_LINEAR));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "margin", 11));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "margin", 12));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "margin", 13));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "margin", 14));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "padding", 7));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "padding", 8));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "padding", 9));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "padding", 10));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "border", 0));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "box-shadow", 0));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "font-weight", 51));
    CHECK(kui_node_bind_dom_style(app, dom, "count", span, "line-height", 52));
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode label = kui_node(app, KUI_TEXT, root, "count");
    kui_node_text(app, label, "0");
    kui_node_f32(app, label, KUI_PROP_FONT_SIZE, 20.0);
    kui_frame_end(app);
    CHECK(strcmp(node_text(app, "count"), "42") == 0);
    kui_node_tooltip(app, label, "count tip");
    CHECK(strcmp(record_tooltip(app, "count"), "count tip") == 0);
    KuiAppRec *transition_record = kui_internal_app(app);
    double initial_width = 0.0;
    for (int i = 0; i < transition_record->node_count; i++)
        if (transition_record->nodes[i].used && strcmp(transition_record->nodes[i].key, "count") == 0)
            initial_width = transition_record->nodes[i].style.width;
    CHECK(initial_width == 100.0);
    CHECK(kui_js_eval(js, "document.querySelector('#count').classList.add('wide')", "bind.js", error, sizeof(error)));
    kui_frame_begin(app);
    root = kui_node(app, KUI_COLUMN, 0, "root");
    label = kui_node(app, KUI_TEXT, root, "count");
    kui_node_text(app, label, "0");
    kui_frame_end(app);
    CHECK(kui_app_animating(app));
    kui_app_tick(app, 50.0);
    double mid_width = 0.0;
    for (int i = 0; i < transition_record->node_count; i++)
        if (transition_record->nodes[i].used && strcmp(transition_record->nodes[i].key, "count") == 0)
            mid_width = transition_record->nodes[i].style.width;
    CHECK(mid_width > 120.0 && mid_width < 180.0);

    kui_dom_add_rule(dom, ".hidden", "display", "none");
    kui_dom_add_rule(dom, ".spaced", "margin", "4px 8px");
    kui_dom_add_rule(dom, ".spaced", "padding", "2px 3px 4px 5px");
    kui_dom_add_rule(dom, ".spaced", "border", "2px solid #ff0000");
    kui_dom_add_rule(dom, ".spaced", "box-shadow", "0 4px 12px #ff0000");
    kui_dom_add_rule(dom, ".spaced", "font-weight", "bold");
    kui_dom_add_rule(dom, ".spaced", "line-height", "1.5");
    CHECK(kui_js_eval(js, "document.querySelector('#count').classList.add('hidden'); "
                       "document.querySelector('#count').classList.add('spaced'); "
                       "document.querySelector('#count').textContent = 'next'", "bind.js", error, sizeof(error)));
    kui_frame_begin(app);
    root = kui_node(app, KUI_COLUMN, 0, "root");
    label = kui_node(app, KUI_TEXT, root, "count");
    kui_node_text(app, label, "0");
    kui_frame_end(app);
    CHECK(strcmp(node_text(app, "count"), "next") == 0);
    KuiAppRec *record = kui_internal_app(app);
    bool hidden = false;
    for (int i = 0; i < record->node_count; i++) {
        if (record->nodes[i].used && strcmp(record->nodes[i].key, "count") == 0) hidden = record->nodes[i].hidden;
    }
    CHECK(hidden);
    KuiStyle *spacing = NULL;
    for (int i = 0; i < record->node_count; i++) {
        if (record->nodes[i].used && strcmp(record->nodes[i].key, "count") == 0)
            spacing = &record->nodes[i].style;
    }
    CHECK(spacing != NULL);
    if (spacing != NULL) {
        CHECK(spacing->margin[0] == 8.0 && spacing->margin[1] == 4.0);
        CHECK(spacing->margin[2] == 8.0 && spacing->margin[3] == 4.0);
        CHECK(spacing->padding[0] == 5.0 && spacing->padding[1] == 2.0);
        CHECK(spacing->padding[2] == 3.0 && spacing->padding[3] == 4.0);
        CHECK(spacing->border[0] == 2.0 && spacing->border[1] == 2.0);
        CHECK(spacing->border[2] == 2.0 && spacing->border[3] == 2.0);
        CHECK(spacing->border_color == 0xFF0000FFu);
        CHECK(spacing->shadow_y == 4.0 && spacing->shadow_blur == 12.0);
        CHECK(spacing->shadow_color == 0xFF0000FFu);
        CHECK(spacing->font_weight == 700.0);
        CHECK(spacing->line_height == 1.5);
    }
    kui_node_clear_dom_bindings(app);

    kui_app_destroy(app);
    kui_js_destroy(js);
    kui_dom_destroy(dom);
    if (failures != 0) return 1;
    printf("dom binding tests passed\n");
    return 0;
}
