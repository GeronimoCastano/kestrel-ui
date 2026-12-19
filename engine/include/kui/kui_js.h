#ifndef KUI_JS_H
#define KUI_JS_H

#include <stdbool.h>
#include <stddef.h>

#include "kui_dom.h"

#ifdef __cplusplus
extern "C" {
#endif

/* QuickJS host with a small DOM binding. This is a runtime foundation, not a
 * browser: there is no HTML parser, CSSOM application, timers, fetch or full
 * DOM surface yet. */
typedef struct KuiJs KuiJs;

KuiJs *kui_js_create(KuiDom *dom);
void kui_js_destroy(KuiJs *js);
void kui_js_set_storage_path(KuiJs *js, const char *path);
void kui_js_set_storage_from_env(KuiJs *js);
void kui_js_set_viewport(KuiJs *js, int width, int height, double pixel_ratio);
bool kui_js_eval(KuiJs *js, const char *source, const char *filename,
                 char *error, size_t error_capacity);
const char *kui_js_result(KuiJs *js);
const char *kui_js_console(KuiJs *js);
bool kui_js_eval_simple(KuiJs *js, const char *source);
int kui_js_eval_int(KuiJs *js, const char *source, int fallback);
const char *kui_js_error(KuiJs *js);
bool kui_js_dispatch(KuiJs *js, KuiDomNode *node, const char *event_type);
void kui_js_set_event_pointer(KuiJs *js, double x, double y, int button, int mods);
void kui_js_set_event_key(KuiJs *js, const char *key, int code, bool repeat, int mods);
bool kui_js_last_default_prevented(KuiJs *js);
/* Advance one host frame by delta_ms. Run ready timer tasks, then the
 * animation-frame callbacks selected for this frame, then idle callbacks. */
void kui_js_tick(KuiJs *js, double delta_ms);
void kui_js_set_step_budget(KuiJs *js, int steps);

#ifdef __cplusplus
}
#endif

#endif
