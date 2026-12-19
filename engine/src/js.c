#include "kui/kui_js.h"
#include "kui/kui.h"
#include "kui/kui_dom.h"

#include "quickjs.h"

#include "js_fetch_shim.h"
#include "js_net.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KUI_JS_RESULT 4096
#define KUI_JS_ERROR 512
#define KUI_JS_MAX_LISTENERS 64
#define KUI_JS_MAX_TIMERS 64
#define KUI_JS_MAX_STORAGE 64

typedef struct KuiJsStorageItem {
    bool used;
    char key[64];
    char value[256];
} KuiJsStorageItem;

typedef enum { JS_TIMEOUT, JS_INTERVAL, JS_FRAME, JS_IDLE } TimerKind;

typedef struct KuiJsCallback {
    int refs;
    int argc;
    JSValue function;
    JSValue argv[];
} KuiJsCallback;

typedef struct KuiJsTimer {
    int64_t id;
    double due;
    double interval;
    TimerKind kind;
    KuiJsCallback *callback;
} KuiJsTimer;

/* Where a listener is attached: an element, the document or the window. */
enum { KUI_JS_TARGET_ELEMENT = 0, KUI_JS_TARGET_DOCUMENT = 1, KUI_JS_TARGET_WINDOW = 2 };

/* Longest event type a listener can name. Longer names are rejected on add. */
#define KUI_JS_EVENT_NAME 64

typedef struct KuiJsListener {
    KuiDomNode *node;
    uint64_t id;
    char event[KUI_JS_EVENT_NAME];
    bool capture;
    bool once;
    bool passive;
    int target_kind;
    JSValue function;
} KuiJsListener;

typedef struct KuiJsClick {
    KuiDomNode *node;
    const struct KuiJsClick *previous;
} KuiJsClick;

typedef struct KuiJsObserver {
    bool active;
    KuiDomNode *target;
    bool child_list;
    bool attributes;
    bool character_data;
    bool subtree;
    JSValue callback;
    JSValue self;
} KuiJsObserver;

#define KUI_JS_MAX_OBSERVERS 8

typedef struct KuiJsFetch {
    struct KuiJsFetch *next;
    int32_t id;
    KuiNetRequest *request;
    JSValue settle;
    bool due;                    /* finished before this tick's delivery pass began */
} KuiJsFetch;

struct KuiJs {
    JSRuntime *runtime;
    JSContext *context;
    KuiDom *dom;
    KuiDomNode *root;
    bool viewport_set;
    int viewport_width;
    int viewport_height;
    double idle_remaining_ms;
    int timer_depth;
    double event_x;
    double event_y;
    int event_button;
    int event_mods;
    char event_key[32];
    int event_keycode;
    bool event_repeat;
    bool last_prevented;
    KuiJsObserver observers[KUI_JS_MAX_OBSERVERS];
    int mutation_depth;
    JSValue elements, inline_styles, class_lists;
    JSValue event_ctor, event_proto;
    JSClassID element_class;
    JSClassID list_class;
    JSClassID style_class;
    char result[KUI_JS_RESULT];
    char console[KUI_JS_RESULT];
    char storage_path[512];
    bool storage_loaded;
    char error[KUI_JS_ERROR];
    int budget;
    int steps;
    bool aborted;
    KuiJsListener listeners[KUI_JS_MAX_LISTENERS];
    int listener_count;
    uint64_t next_listener_id;
    const KuiJsClick *click;
    KuiJsStorageItem storage[2][KUI_JS_MAX_STORAGE];
    KuiJsTimer timers[KUI_JS_MAX_TIMERS];
    int timer_count;
    int64_t next_timer_id;
    int script_depth;
    double now_ms;
    KuiJsFetch *fetches;
};

static JSValue wrap_element(KuiJs *js, KuiDomNode *node);
static JSValue js_element_query_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);

static JSValue js_element_dispatch_event(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
static JSValue js_document_dispatch_event(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
static JSValue js_window_dispatch_event(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
static JSValue js_report_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
static JSValue js_fetch_start(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
static JSValue js_fetch_cancel(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
static JSValue js_utf8_encode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
static JSValue js_utf8_decode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);

/* Installs the fetch surface on first use. Until then each name is an accessor, so a page that never
 * touches networking never compiles the shim. A value the page assigns before first use is kept. */
static const char fetch_lazy[] =
    "(function () {\n"
    "  const load = __kui_fetch_load;\n"
    "  delete globalThis.__kui_fetch_load;\n"
    "  const names = ['fetch', 'Headers', 'Request', 'Response', 'AbortController', 'AbortSignal',\n"
    "    'XMLHttpRequest', 'ProgressEvent', 'TextEncoder', 'TextDecoder'];\n"
    "  let installed = false;\n"
    "  function install() {\n"
    "    if (installed) return;\n"
    "    installed = true;\n"
    "    const kept = {};\n"
    "    for (const name of names) {\n"
    "      const own = Object.getOwnPropertyDescriptor(globalThis, name);\n"
    "      if (own !== undefined && !own.get) kept[name] = own.value;\n"
    "      delete globalThis[name];\n"
    "    }\n"
    "    load();\n"
    "    for (const name of names) {\n"
    "      if (Object.prototype.hasOwnProperty.call(kept, name)) globalThis[name] = kept[name];\n"
    "    }\n"
    "  }\n"
    "  for (const name of names) {\n"
    "    Object.defineProperty(globalThis, name, {\n"
    "      configurable: true,\n"
    "      enumerable: false,\n"
    "      get() { install(); return globalThis[name]; },\n"
    "      set(value) {\n"
    "        Object.defineProperty(globalThis, name, { value: value, writable: true, configurable: true, enumerable: true });\n"
    "      },\n"
    "    });\n"
    "  }\n"
    "})();\n";

/* __kui_fetch_load(): binds the four natives, then evaluates the shim. The shim captures the natives,
 * deletes them, and replaces the lazy accessors with data properties. */
static JSValue js_fetch_load(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    (void)argc;
    (void)argv;
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "__kui_fetch_start", JS_NewCFunction(ctx, js_fetch_start, "__kui_fetch_start", 7));
    JS_SetPropertyStr(ctx, global, "__kui_fetch_cancel", JS_NewCFunction(ctx, js_fetch_cancel, "__kui_fetch_cancel", 1));
    JS_SetPropertyStr(ctx, global, "__kui_utf8_encode", JS_NewCFunction(ctx, js_utf8_encode, "__kui_utf8_encode", 1));
    JS_SetPropertyStr(ctx, global, "__kui_utf8_decode", JS_NewCFunction(ctx, js_utf8_decode, "__kui_utf8_decode", 4));
    JS_FreeValue(ctx, global);
    return JS_Eval(ctx, kui_fetch_shim, sizeof(kui_fetch_shim) - 1, "kestrel-fetch.js", JS_EVAL_TYPE_GLOBAL);
}

static KuiDomNode *node_arg(JSContext *ctx, JSValueConst value) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (!JS_IsObject(value)) return NULL;
    return (KuiDomNode *)JS_GetOpaque(value, js->element_class);
}

static void js_mutation_hook(void *opaque, KuiDom *dom, KuiDomNode *target,
                             int kind, const char *attribute,
                             KuiDomNode *child, bool added) {
    (void)dom;
    KuiJs *js = (KuiJs *)opaque;
    if (js == NULL || js->context == NULL || js->mutation_depth > 0) return;
    for (int i = 0; i < KUI_JS_MAX_OBSERVERS; i++) {
        KuiJsObserver *observer = &js->observers[i];
        if (!observer->active) continue;
        if (observer->target != target &&
            !(observer->subtree && kui_dom_contains(observer->target, target))) continue;
        if ((kind == 0 && !observer->child_list) ||
            (kind == 1 && !observer->attributes) ||
            (kind == 2 && !observer->character_data)) continue;
        JSContext *ctx = js->context;
        JSValue record = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, record, "type", JS_NewString(ctx,
            kind == 0 ? "childList" : kind == 1 ? "attributes" : "characterData"));
        JS_SetPropertyStr(ctx, record, "target", wrap_element(js, target));
        JSValue added_nodes = JS_NewArray(ctx);
        JSValue removed_nodes = JS_NewArray(ctx);
        if (child != NULL) JS_SetPropertyUint32(ctx, added ? added_nodes : removed_nodes, 0,
                                               wrap_element(js, child));
        JS_SetPropertyStr(ctx, record, "addedNodes", added_nodes);
        JS_SetPropertyStr(ctx, record, "removedNodes", removed_nodes);
        JS_SetPropertyStr(ctx, record, "attributeName",
                          attribute != NULL ? JS_NewString(ctx, attribute) : JS_NULL);
        JS_SetPropertyStr(ctx, record, "oldValue", JS_NULL);
        JSValue records = JS_NewArray(ctx);
        JS_SetPropertyUint32(ctx, records, 0, record);
        JSValue args[2] = {records, JS_DupValue(ctx, observer->self)};
        js->mutation_depth++;
        JSValue result = JS_Call(ctx, observer->callback, JS_UNDEFINED, 2, args);
        js->mutation_depth--;
        JS_FreeValue(ctx, args[1]);
        JS_FreeValue(ctx, records);
        if (JS_IsException(result)) JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, result);
    }
}


static char *text_content(KuiDomNode *node) {
    size_t capacity = 128;
    size_t used = 0;
    char *buffer = malloc(capacity);
    if (buffer == NULL) return NULL;
    buffer[0] = '\0';
    if (node == NULL) return buffer;
    if (kui_dom_is_text(node)) {
        snprintf(buffer, capacity, "%s", kui_dom_text_value(node));
        return buffer;
    }
    KuiDomNode *child = kui_dom_first_child(node);
    while (child != NULL) {
        char *part = text_content(child);
        if (part != NULL) {
            size_t length = strlen(part);
            while (used + length + 1 > capacity) {
                capacity *= 2;
                char *grown = realloc(buffer, capacity);
                if (grown == NULL) { free(part); free(buffer); return NULL; }
                buffer = grown;
            }
            memcpy(buffer + used, part, length + 1);
            used += length;
            free(part);
        }
        child = kui_dom_next_sibling(child);
    }
    return buffer;
}

static JSValue js_get_text(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL) return JS_NULL;
    char *text = text_content(node);
    if (text == NULL) return JS_ThrowOutOfMemory(ctx);
    JSValue value = JS_NewString(ctx, text);
    free(text);
    return value;
}

static JSValue js_set_text(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || argc < 1) return JS_UNDEFINED;
    const char *text = JS_ToCString(ctx, argv[0]);
    if (text == NULL) return JS_EXCEPTION;
    bool changed = kui_dom_set_text(js->dom, node, text);
    JS_FreeCString(ctx, text);
    return changed ? JS_UNDEFINED : JS_ThrowRangeError(ctx, "DOM text storage exhausted");
}

static void clear_children(KuiJs *js, KuiDomNode *node) {
    KuiDomNode *child = kui_dom_first_child(node);
    while (child != NULL) {
        KuiDomNode *next = kui_dom_next_sibling(child);
        kui_dom_remove(js->dom, child);
        child = next;
    }
}

static bool is_name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_' || c == ':';
}

static void decode_entities(const char *source, char *out, size_t capacity) {
    size_t used = 0;
    while (*source != '\0' && used + 1 < capacity) {
        if (*source != '&') { out[used++] = *source++; continue; }
        const char *semi = strchr(source, ';');
        if (semi == NULL || semi - source > 10) { out[used++] = *source++; continue; }
        const char *body = source + 1;
        size_t length = (size_t)(semi - body);
        if (strncmp(body, "amp", length) == 0 && length == 3) out[used++] = '&';
        else if (strncmp(body, "lt", length) == 0 && length == 2) out[used++] = '<';
        else if (strncmp(body, "gt", length) == 0 && length == 2) out[used++] = '>';
        else if (strncmp(body, "quot", length) == 0 && length == 4) out[used++] = '"';
        else if (strncmp(body, "apos", length) == 0 && length == 4) out[used++] = '\'';
        else if (strncmp(body, "nbsp", length) == 0 && length == 4) {
            if (used + 2 >= capacity) break;
            out[used++] = (char)0xC2; out[used++] = (char)0xA0;
        } else if (body[0] == '#') {
            unsigned long code = 0;
            bool hex = body[1] == 'x' || body[1] == 'X';
            for (size_t i = hex ? 2 : 1; i < length; i++) {
                int digit = body[i] >= '0' && body[i] <= '9' ? body[i] - '0' :
                            body[i] >= 'a' && body[i] <= 'f' ? body[i] - 'a' + 10 :
                            body[i] >= 'A' && body[i] <= 'F' ? body[i] - 'A' + 10 : -1;
                if (digit < 0) { code = 0; break; }
                code = code * (hex ? 16 : 10) + (unsigned long)digit;
            }
            if (code > 0 && code <= 0x10FFFF) {
                if (code < 0x80) out[used++] = (char)code;
                else if (code < 0x800 && used + 2 < capacity) {
                    out[used++] = (char)(0xC0 | (code >> 6));
                    out[used++] = (char)(0x80 | (code & 0x3F));
                } else if (used + 3 < capacity) {
                    out[used++] = (char)(0xE0 | (code >> 12));
                    out[used++] = (char)(0x80 | ((code >> 6) & 0x3F));
                    out[used++] = (char)(0x80 | (code & 0x3F));
                }
            } else { out[used++] = *source++; continue; }
        } else { out[used++] = *source++; continue; }
        source = semi + 1;
    }
    out[used] = '\0';
}

static void parse_html_fragment(KuiJs *js, KuiDomNode *root, const char *html) {
    KuiDomNode *stack[128];
    int depth = 0;
    stack[depth++] = root;
    const char *p = html;
    int created = 0;
    while (*p != '\0' && created < 256) {
        KuiDomNode *parent = stack[depth - 1];
        if (*p != '<') {
            const char *start = p;
            while (*p != '\0' && *p != '<') p++;
            char raw[512];
            size_t length = (size_t)(p - start);
            if (length >= sizeof(raw)) length = sizeof(raw) - 1;
            memcpy(raw, start, length); raw[length] = '\0';
            char text[256];
            decode_entities(raw, text, sizeof(text));
            if (text[0] != '\0') {
                KuiDomNode *node = kui_dom_text(js->dom, text);
                if (node != NULL) { kui_dom_append(js->dom, parent, node); created++; }
            }
            continue;
        }
        if (p[1] == '/') {
            p += 2;
            while (*p != '\0' && *p != '>') p++;
            if (*p == '>') p++;
            if (depth > 1) depth--;
            continue;
        }
        p++;
        while (*p == ' ') p++;
        const char *name_start = p;
        while (is_name_char(*p)) p++;
        char tag[64];
        size_t name_length = (size_t)(p - name_start);
        if (name_length == 0 || name_length >= sizeof(tag)) {
            while (*p != '\0' && *p != '>') p++;
            if (*p == '>') p++;
            continue;
        }
        memcpy(tag, name_start, name_length); tag[name_length] = '\0';
        KuiDomNode *element = kui_dom_element(js->dom, tag);
        if (element == NULL) break;
        kui_dom_append(js->dom, parent, element);
        created++;
        bool self_closing = false;
        while (*p != '\0' && *p != '>') {
            while (*p == ' ') p++;
            if (*p == '/') { self_closing = true; p++; continue; }
            if (*p == '>') break;
            const char *attr_start = p;
            while (is_name_char(*p) || *p == '.') p++;
            char attr_name[64];
            size_t attr_length = (size_t)(p - attr_start);
            if (attr_length == 0 || attr_length >= sizeof(attr_name)) { p++; continue; }
            memcpy(attr_name, attr_start, attr_length); attr_name[attr_length] = '\0';
            while (*p == ' ') p++;
            char attr_value[256] = "";
            if (*p == '=') {
                p++;
                while (*p == ' ') p++;
                char quote = 0;
                if (*p == '"' || *p == '\'') quote = *p++;
                const char *value_start = p;
                if (quote != 0) while (*p != '\0' && *p != quote) p++;
                else while (*p != '\0' && *p != ' ' && *p != '>') p++;
                size_t value_length = (size_t)(p - value_start);
                if (value_length >= sizeof(attr_value)) value_length = sizeof(attr_value) - 1;
                char raw_value[256];
                memcpy(raw_value, value_start, value_length); raw_value[value_length] = '\0';
                decode_entities(raw_value, attr_value, sizeof(attr_value));
                if (quote != 0 && *p == quote) p++;
            }
            kui_dom_set_attribute(js->dom, element, attr_name, attr_value);
        }
        if (*p == '>') p++;
        if (!self_closing && depth < 128) stack[depth++] = element;
    }
}

static JSValue js_set_inner_html(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || argc < 1) return JS_UNDEFINED;
    const char *html = JS_ToCString(ctx, argv[0]);
    if (html == NULL) return JS_EXCEPTION;
    clear_children(js, node);
    parse_html_fragment(js, node, html);
    JS_FreeCString(ctx, html);
    return JS_UNDEFINED;
}

static void serialize_html(KuiDomNode *node, char *out, size_t capacity, size_t *used) {
    if (node == NULL || *used + 1 >= capacity) return;
    if (kui_dom_is_text(node)) {
        const char *text = kui_dom_text_value(node);
        while (*text != '\0' && *used + 1 < capacity) {
            if (*text == '<') { if (*used + 4 >= capacity) break; memcpy(out + *used, "&lt;", 4); *used += 4; }
            else if (*text == '>') { if (*used + 4 >= capacity) break; memcpy(out + *used, "&gt;", 4); *used += 4; }
            else if (*text == '&') { if (*used + 5 >= capacity) break; memcpy(out + *used, "&amp;", 5); *used += 5; }
            else out[(*used)++] = *text;
            text++;
        }
        out[*used] = '\0';
        return;
    }
    int written = snprintf(out + *used, capacity - *used, "<%s", kui_dom_tag(node));
    if (written > 0) *used += (size_t)written;
    for (int i = 0; i < kui_dom_attribute_count(node); i++) {
        const char *name = kui_dom_attribute_name(node, i);
        const char *value = kui_dom_attribute_value(node, i);
        written = snprintf(out + *used, capacity - *used, " %s=\"", name);
        if (written > 0) *used += (size_t)written;
        for (const char *p = value; *p != '\0' && *used + 7 < capacity; p++) {
            const char *entity = *p == '&' ? "&amp;" : *p == '"' ? "&quot;" :
                                 *p == '<' ? "&lt;" : *p == '>' ? "&gt;" : NULL;
            if (entity != NULL) {
                size_t length = strlen(entity);
                memcpy(out + *used, entity, length);
                *used += length;
            } else {
                out[(*used)++] = *p;
            }
        }
        if (*used + 2 < capacity) { out[(*used)++] = '"'; out[*used] = '\0'; }
    }
    written = snprintf(out + *used, capacity - *used, ">");
    if (written > 0) *used += (size_t)written;
    for (KuiDomNode *child = kui_dom_first_child(node); child != NULL; child = kui_dom_next_sibling(child))
        serialize_html(child, out, capacity, used);
    written = snprintf(out + *used, capacity - *used, "</%s>", kui_dom_tag(node));
    if (written > 0) *used += (size_t)written;
}

static JSValue js_get_inner_html(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL) return JS_NewString(ctx, "");
    char buffer[4096];
    size_t used = 0;
    for (KuiDomNode *child = kui_dom_first_child(node); child != NULL; child = kui_dom_next_sibling(child))
        serialize_html(child, buffer, sizeof(buffer), &used);
    buffer[used] = '\0';
    return JS_NewString(ctx, buffer);
}

static JSValue js_get_tag(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiDomNode *node = node_arg(ctx, this_val);
    return JS_NewString(ctx, node != NULL ? kui_dom_tag(node) : "");
}

static JSValue js_get_id(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiDomNode *node = node_arg(ctx, this_val);
    return JS_NewString(ctx, node != NULL ? kui_dom_attribute(node, "id") : "");
}

static JSValue js_set_id(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || argc < 1) return JS_UNDEFINED;
    const char *value = JS_ToCString(ctx, argv[0]);
    if (value == NULL) return JS_EXCEPTION;
    kui_dom_set_attribute(js->dom, node, "id", value);
    JS_FreeCString(ctx, value);
    return JS_UNDEFINED;
}

static JSValue js_get_class_name(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiDomNode *node = node_arg(ctx, this_val);
    return JS_NewString(ctx, node != NULL ? kui_dom_attribute(node, "class") : "");
}

static JSValue js_set_class_name(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || argc < 1) return JS_UNDEFINED;
    const char *value = JS_ToCString(ctx, argv[0]);
    if (value == NULL) return JS_EXCEPTION;
    kui_dom_set_attribute(js->dom, node, "class", value);
    JS_FreeCString(ctx, value);
    return JS_UNDEFINED;
}

static JSValue js_get_attribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || argc < 1) return JS_NULL;
    const char *name = JS_ToCString(ctx, argv[0]);
    if (name == NULL) return JS_EXCEPTION;
    const char *value = kui_dom_attribute(node, name);
    JSValue result = value[0] != '\0' || kui_dom_has_attribute(node, name)
        ? JS_NewString(ctx, value) : JS_NULL;
    JS_FreeCString(ctx, name);
    return result;
}

static JSValue js_set_attribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || argc < 2) return JS_UNDEFINED;
    const char *name = JS_ToCString(ctx, argv[0]);
    const char *value = JS_ToCString(ctx, argv[1]);
    if (name == NULL || value == NULL) {
        JS_FreeCString(ctx, name);
        JS_FreeCString(ctx, value);
        return JS_EXCEPTION;
    }
    kui_dom_set_attribute(js->dom, node, name, value);
    JS_FreeCString(ctx, name);
    JS_FreeCString(ctx, value);
    return JS_UNDEFINED;
}

static JSValue wrap_element(KuiJs *js, KuiDomNode *node);
static JSValue js_element_query_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);

static JSValue js_append_child(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *parent = node_arg(ctx, this_val);
    if (parent == NULL || argc < 1) return JS_ThrowTypeError(ctx, "appendChild requires a Node");
    KuiDomNode *child = node_arg(ctx, argv[0]);
    if (child == NULL) return JS_ThrowTypeError(ctx, "appendChild expects an element");
    if (!kui_dom_append(js->dom, parent, child)) {
        return JS_ThrowDOMException(ctx, "HierarchyRequestError", "Invalid parent or child");
    }
    return JS_DupValue(ctx, argv[0]);
}

static JSValue js_remove(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node != NULL) kui_dom_remove(js->dom, node);
    return JS_UNDEFINED;
}

static JSValue js_element_parent(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    KuiDomNode *parent = node != NULL ? kui_dom_parent(node) : NULL;
    return parent != NULL ? wrap_element(js, parent) : JS_NULL;
}

static JSValue js_element_children(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    JSValue array = JS_NewArray(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL) return array;
    uint32_t index = 0;
    for (KuiDomNode *child = kui_dom_first_child(node); child != NULL; child = kui_dom_next_sibling(child)) {
        if (!kui_dom_is_text(child)) JS_SetPropertyUint32(ctx, array, index++, wrap_element(js, child));
    }
    return array;
}

static JSValue js_element_first_child(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    for (KuiDomNode *child = node != NULL ? kui_dom_first_child(node) : NULL;
         child != NULL; child = kui_dom_next_sibling(child)) {
        if (!kui_dom_is_text(child)) return wrap_element(js, child);
    }
    return JS_NULL;
}

static JSValue js_element_next_sibling(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    for (KuiDomNode *sibling = node != NULL ? kui_dom_next_sibling(node) : NULL;
         sibling != NULL; sibling = kui_dom_next_sibling(sibling)) {
        if (!kui_dom_is_text(sibling)) return wrap_element(js, sibling);
    }
    return JS_NULL;
}

static JSValue js_element_query(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || argc < 1) return JS_NULL;
    const char *selector = JS_ToCString(ctx, argv[0]);
    if (selector == NULL) return JS_EXCEPTION;
    KuiDomNode *found = kui_dom_query(js->dom, node, selector);
    JS_FreeCString(ctx, selector);
    return found != NULL ? wrap_element(js, found) : JS_NULL;
}

static JSValue js_matches(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || argc < 1) return JS_FALSE;
    const char *selector = JS_ToCString(ctx, argv[0]);
    if (selector == NULL) return JS_EXCEPTION;
    int specificity = 0;
    bool matched = kui_dom_matches_selector(node, selector, &specificity) != 0;
    JS_FreeCString(ctx, selector);
    return JS_NewBool(ctx, matched);
}

static JSValue js_closest(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || argc < 1) return JS_NULL;
    const char *selector = JS_ToCString(ctx, argv[0]);
    if (selector == NULL) return JS_EXCEPTION;
    KuiDomNode *found = NULL;
    for (KuiDomNode *it = node; it != NULL; it = kui_dom_parent(it)) {
        int specificity = 0;
        if (!kui_dom_is_text(it) && kui_dom_matches_selector(it, selector, &specificity)) {
            found = it;
            break;
        }
    }
    JS_FreeCString(ctx, selector);
    return found != NULL ? wrap_element(js, found) : JS_NULL;
}

static JSValue js_remove_child(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *parent = node_arg(ctx, this_val);
    KuiDomNode *child = argc ? node_arg(ctx, argv[0]) : NULL;
    if (!parent || !child) return JS_ThrowTypeError(ctx, "removeChild requires a Node");
    if (kui_dom_parent(child) != parent)
        return JS_ThrowDOMException(ctx, "NotFoundError", "Node is not a child of this parent");
    kui_dom_remove(js->dom, child);
    return JS_DupValue(ctx, argv[0]);
}

static JSValue js_insert_before(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *parent = node_arg(ctx, this_val);
    KuiDomNode *child = argc ? node_arg(ctx, argv[0]) : NULL;
    if (!parent || !child || argc < 2) return JS_ThrowTypeError(ctx, "insertBefore requires two arguments");
    KuiDomNode *before = node_arg(ctx, argv[1]);
    if (!before && !JS_IsNull(argv[1]) && !JS_IsUndefined(argv[1]))
        return JS_ThrowTypeError(ctx, "Reference must be a Node or null");
    if (!kui_dom_insert_before(js->dom, parent, child, before)) {
        for (KuiDomNode *it = parent; it; it = kui_dom_parent(it))
            if (it == child) return JS_ThrowDOMException(ctx, "HierarchyRequestError", "Invalid ancestor");
        if (kui_dom_is_text(parent)) return JS_ThrowDOMException(ctx, "HierarchyRequestError", "Invalid parent");
        return JS_ThrowDOMException(ctx, "NotFoundError", "Reference is not a child of this parent");
    }
    return JS_DupValue(ctx, argv[0]);
}

static JSValue js_remove_attribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || argc < 1) return JS_UNDEFINED;
    const char *name = JS_ToCString(ctx, argv[0]);
    if (name == NULL) return JS_EXCEPTION;
    kui_dom_remove_attribute(js->dom, node, name);
    JS_FreeCString(ctx, name);
    return JS_UNDEFINED;
}

static JSValue js_has_attribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || argc < 1) return JS_FALSE;
    const char *name = JS_ToCString(ctx, argv[0]);
    if (name == NULL) return JS_EXCEPTION;
    bool present = kui_dom_has_attribute(node, name);
    JS_FreeCString(ctx, name);
    return JS_NewBool(ctx, present);
}

static JSValue js_list_add(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = (KuiDomNode *)JS_GetOpaque(this_val, js->list_class);
    if (node == NULL || argc < 1) return JS_UNDEFINED;
    const char *name = JS_ToCString(ctx, argv[0]);
    if (name == NULL) return JS_EXCEPTION;
    kui_dom_class_add(js->dom, node, name);
    JS_FreeCString(ctx, name);
    return JS_UNDEFINED;
}

static JSValue js_list_remove(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = (KuiDomNode *)JS_GetOpaque(this_val, js->list_class);
    if (node == NULL || argc < 1) return JS_UNDEFINED;
    const char *name = JS_ToCString(ctx, argv[0]);
    if (name == NULL) return JS_EXCEPTION;
    kui_dom_class_remove(js->dom, node, name);
    JS_FreeCString(ctx, name);
    return JS_UNDEFINED;
}

static JSValue js_list_toggle(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = (KuiDomNode *)JS_GetOpaque(this_val, js->list_class);
    if (node == NULL || argc < 1) return JS_FALSE;
    const char *name = JS_ToCString(ctx, argv[0]);
    if (name == NULL) return JS_EXCEPTION;
    bool on;
    if (argc > 1) {
        on = JS_ToBool(ctx, argv[1]) > 0;
        if (on) kui_dom_class_add(js->dom, node, name);
        else kui_dom_class_remove(js->dom, node, name);
    } else {
        on = kui_dom_class_toggle(js->dom, node, name);
    }
    JS_FreeCString(ctx, name);
    return JS_NewBool(ctx, on);
}

static JSValue js_list_length(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = (KuiDomNode *)JS_GetOpaque(this_val, js->list_class);
    if (node == NULL) return JS_NewInt32(ctx, 0);
    const char *classes = kui_dom_attribute(node, "class");
    int count = 0;
    bool in_name = false;
    for (const char *p = classes; ; p++) {
        if (*p == '\0' || *p == ' ' || *p == '\t') {
            if (in_name) count++;
            in_name = false;
            if (*p == '\0') break;
        } else {
            in_name = true;
        }
    }
    return JS_NewInt32(ctx, count);
}

static JSValue js_list_item(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = (KuiDomNode *)JS_GetOpaque(this_val, js->list_class);
    int wanted = 0;
    if (argc > 0) JS_ToInt32(ctx, &wanted, argv[0]);
    if (node == NULL || wanted < 0) return JS_NULL;
    const char *classes = kui_dom_attribute(node, "class");
    int index = 0;
    const char *start = NULL;
    for (const char *p = classes; ; p++) {
        if (*p == '\0' || *p == ' ' || *p == '\t') {
            if (start != NULL) {
                if (index == wanted) return JS_NewStringLen(ctx, start, (size_t)(p - start));
                index++;
                start = NULL;
            }
            if (*p == '\0') break;
        } else if (start == NULL) {
            start = p;
        }
    }
    return JS_NULL;
}

static JSValue js_list_contains(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = (KuiDomNode *)JS_GetOpaque(this_val, js->list_class);
    if (node == NULL || argc < 1) return JS_FALSE;
    const char *name = JS_ToCString(ctx, argv[0]);
    if (name == NULL) return JS_EXCEPTION;
    bool on = kui_dom_class_contains(node, name);
    JS_FreeCString(ctx, name);
    return JS_NewBool(ctx, on);
}

static const char *const style_properties[] = {
    "display", "color", "background-color", "width", "height", "opacity",
    "font-size", "border-radius", "border-color", "font-weight", "text-align",
};

static KuiDomNode *style_node(JSContext *ctx, JSValueConst value) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    return (KuiDomNode *)JS_GetOpaque(value, js->style_class);
}

static JSValue js_style_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = style_node(ctx, this_val);
    if (node == NULL || magic < 0 || magic >= (int)(sizeof(style_properties) / sizeof(style_properties[0])))
        return JS_NewString(ctx, "");
    return JS_NewString(ctx, kui_dom_computed(js->dom, node, style_properties[magic]));
}

static JSValue js_style_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = style_node(ctx, this_val);
    if (node == NULL || argc < 1 || magic < 0 || magic >= (int)(sizeof(style_properties) / sizeof(style_properties[0])))
        return JS_UNDEFINED;
    const char *value = JS_ToCString(ctx, argv[0]);
    if (value == NULL) return JS_EXCEPTION;
    kui_dom_set_inline(js->dom, node, style_properties[magic], value);
    JS_FreeCString(ctx, value);
    return JS_UNDEFINED;
}

static JSValue js_style_set_property(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = style_node(ctx, this_val);
    if (node == NULL || argc < 2) return JS_UNDEFINED;
    const char *name = JS_ToCString(ctx, argv[0]);
    const char *value = JS_ToCString(ctx, argv[1]);
    if (name == NULL || value == NULL) {
        JS_FreeCString(ctx, name); JS_FreeCString(ctx, value);
        return JS_EXCEPTION;
    }
    kui_dom_set_inline(js->dom, node, name, value);
    JS_FreeCString(ctx, name); JS_FreeCString(ctx, value);
    return JS_UNDEFINED;
}

static JSValue js_style_get_property(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = style_node(ctx, this_val);
    if (node == NULL || argc < 1) return JS_NewString(ctx, "");
    const char *name = JS_ToCString(ctx, argv[0]);
    if (name == NULL) return JS_EXCEPTION;
    JSValue result = JS_NewString(ctx, kui_dom_computed(js->dom, node, name));
    JS_FreeCString(ctx, name);
    return result;
}

static JSValue js_style_remove_property(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = style_node(ctx, this_val);
    if (node == NULL || argc < 1) return JS_UNDEFINED;
    const char *name = JS_ToCString(ctx, argv[0]);
    if (name == NULL) return JS_EXCEPTION;
    kui_dom_set_inline(js->dom, node, name, "");
    JS_FreeCString(ctx, name);
    return JS_UNDEFINED;
}

static void define_accessor(JSContext *ctx, JSValueConst object, const char *name,
                            JSValue getter, JSValue setter, int flags) {
    JSAtom atom = JS_NewAtom(ctx, name);
    JS_DefinePropertyGetSet(ctx, object, atom, getter, setter, flags);
    JS_FreeAtom(ctx, atom);
}

static JSValue new_node_object(KuiJs *js, KuiDomNode *node, JSClassID class_id) {
    JSValue object = JS_NewObjectClass(js->context, class_id);
    if (!JS_IsException(object)) JS_SetOpaque(object, node);
    return object;
}

/* Nodes survive removal for the document lifetime. Each realm owns its own
 * wrappers, including for detached nodes that script may later reinsert. */
static JSValue cached_node_object(KuiJs *js, KuiDomNode *node, JSClassID class_id, JSValueConst cache) {
    int index = kui_dom_node_index(js->dom, node);
    if (index < 0) return JS_NULL;
    JSContext *ctx = js->context;
    JSValue object = JS_GetPropertyUint32(ctx, cache, (uint32_t)index);
    if (!JS_IsUndefined(object)) return object;
    object = new_node_object(js, node, class_id);
    if (JS_IsException(object)) return object;
    if (JS_SetPropertyUint32(ctx, cache, (uint32_t)index, JS_DupValue(ctx, object)) < 0) {
        JS_FreeValue(ctx, object);
        return JS_EXCEPTION;
    }
    return object;
}

static void define_style(KuiJs *js, JSValue style) {
    static const char *const camel[] = {
        "display", "color", "backgroundColor", "width", "height", "opacity",
        "fontSize", "borderRadius", "borderColor", "fontWeight", "textAlign",
    };
    for (int i = 0; i < (int)(sizeof(style_properties) / sizeof(style_properties[0])); i++) {
        define_accessor(js->context, style, camel[i],
            JS_NewCFunctionMagic(js->context, js_style_get, camel[i], 0, JS_CFUNC_generic_magic, i),
            JS_NewCFunctionMagic(js->context, js_style_set, camel[i], 1, JS_CFUNC_generic_magic, i), 0);
    }
    JS_SetPropertyStr(js->context, style, "setProperty",
                      JS_NewCFunction(js->context, js_style_set_property, "setProperty", 2));
    JS_SetPropertyStr(js->context, style, "getPropertyValue",
                      JS_NewCFunction(js->context, js_style_get_property, "getPropertyValue", 1));
    JS_SetPropertyStr(js->context, style, "removeProperty",
                      JS_NewCFunction(js->context, js_style_remove_property, "removeProperty", 1));
}

static JSValue js_get_computed_style(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (argc < 1) return JS_NULL;
    KuiDomNode *node = node_arg(ctx, argv[0]);
    return node != NULL ? new_node_object(js, node, js->style_class) : JS_NULL;
}

static JSValue js_get_style(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    return cached_node_object(js, node, js->style_class, js->inline_styles);
}

static void define_class_list(KuiJs *js, JSValue list) {
    define_accessor(js->context, list, "length",
        JS_NewCFunction(js->context, js_list_length, "length", 0), JS_UNDEFINED, 0);
    JS_SetPropertyStr(js->context, list, "item",
                      JS_NewCFunction(js->context, js_list_item, "item", 1));
}

static JSValue js_get_class_list(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    return cached_node_object(js, node, js->list_class, js->class_lists);
}

static KuiJsTimer *alloc_timer(KuiJs *js) {
    for (int i = 0; i < js->timer_count; i++) {
        if (!js->timers[i].callback) return &js->timers[i];
    }
    if (js->timer_count >= KUI_JS_MAX_TIMERS) return NULL;
    return &js->timers[js->timer_count++];
}

static void storage_save(KuiJs *js) {
    if (js->storage_path[0] == '\0') return;
    FILE *out = fopen(js->storage_path, "w");
    if (out == NULL) return;
    for (int i = 0; i < KUI_JS_MAX_STORAGE; i++) {
        KuiJsStorageItem *item = &js->storage[0][i];
        if (item->used) fprintf(out, "%s\t%s\n", item->key, item->value);
    }
    fclose(out);
}

static void storage_load(KuiJs *js) {
    if (js->storage_loaded || js->storage_path[0] == '\0') return;
    js->storage_loaded = true;
    FILE *in = fopen(js->storage_path, "r");
    if (in == NULL) return;
    char line[1024];
    int slot = 0;
    while (slot < KUI_JS_MAX_STORAGE && fgets(line, sizeof(line), in) != NULL) {
        char *tab = strchr(line, '\t');
        if (tab == NULL) continue;
        *tab = '\0';
        char *value = tab + 1;
        size_t length = strlen(value);
        while (length > 0 && (value[length - 1] == '\n' || value[length - 1] == '\r')) value[--length] = '\0';
        KuiJsStorageItem *item = &js->storage[0][slot++];
        item->used = true;
        snprintf(item->key, sizeof(item->key), "%s", line);
        snprintf(item->value, sizeof(item->value), "%s", value);
    }
    fclose(in);
}

static KuiJsStorageItem *storage_item(KuiJs *js, bool session, const char *key) {
    storage_load(js);
    for (int i = 0; i < KUI_JS_MAX_STORAGE; i++) {
        KuiJsStorageItem *item = &js->storage[session ? 1 : 0][i];
        if (item->used && strcmp(item->key, key) == 0) return item;
    }
    return NULL;
}

static bool storage_session(JSContext *ctx, JSValueConst this_val) {
    JSValue value = JS_GetPropertyStr(ctx, this_val, "__session");
    bool session = JS_ToBool(ctx, value) > 0;
    JS_FreeValue(ctx, value);
    return session;
}

static JSValue js_storage_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (argc < 2) return JS_UNDEFINED;
    const char *key = JS_ToCString(ctx, argv[0]);
    const char *value = JS_ToCString(ctx, argv[1]);
    if (key == NULL || value == NULL) {
        JS_FreeCString(ctx, key);
        JS_FreeCString(ctx, value);
        return JS_EXCEPTION;
    }
    bool session = storage_session(ctx, this_val);
    KuiJsStorageItem *item = storage_item(js, session, key);
    if (item == NULL) {
        for (int i = 0; i < KUI_JS_MAX_STORAGE; i++) {
            if (!js->storage[session ? 1 : 0][i].used) {
                item = &js->storage[session ? 1 : 0][i];
                item->used = true;
                snprintf(item->key, sizeof(item->key), "%s", key);
                break;
            }
        }
    }
    if (item != NULL) snprintf(item->value, sizeof(item->value), "%s", value);
    storage_save(js);
    JS_FreeCString(ctx, key);
    JS_FreeCString(ctx, value);
    return JS_UNDEFINED;
}

static JSValue js_storage_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (argc < 1) return JS_NULL;
    const char *key = JS_ToCString(ctx, argv[0]);
    if (key == NULL) return JS_EXCEPTION;
    KuiJsStorageItem *item = storage_item(js, storage_session(ctx, this_val), key);
    JSValue value = item != NULL ? JS_NewString(ctx, item->value) : JS_NULL;
    JS_FreeCString(ctx, key);
    return value;
}

static JSValue js_storage_remove(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (argc < 1) return JS_UNDEFINED;
    const char *key = JS_ToCString(ctx, argv[0]);
    if (key == NULL) return JS_EXCEPTION;
    KuiJsStorageItem *item = storage_item(js, storage_session(ctx, this_val), key);
    if (item != NULL) item->used = false;
    storage_save(js);
    JS_FreeCString(ctx, key);
    return JS_UNDEFINED;
}

static JSValue js_storage_clear(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    int slot = storage_session(ctx, this_val) ? 1 : 0;
    memset(js->storage[slot], 0, sizeof(js->storage[slot]));
    if (!storage_session(ctx, this_val)) storage_save(js);
    return JS_UNDEFINED;
}

static JSValue make_storage(KuiJs *js, bool session) {
    JSContext *ctx = js->context;
    JSValue object = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, object, "__session", JS_NewBool(ctx, session));
    JS_SetPropertyStr(ctx, object, "setItem", JS_NewCFunction(ctx, js_storage_set, "setItem", 2));
    JS_SetPropertyStr(ctx, object, "getItem", JS_NewCFunction(ctx, js_storage_get, "getItem", 1));
    JS_SetPropertyStr(ctx, object, "removeItem", JS_NewCFunction(ctx, js_storage_remove, "removeItem", 1));
    JS_SetPropertyStr(ctx, object, "clear", JS_NewCFunction(ctx, js_storage_clear, "clear", 0));
    return object;
}

static JSValue js_console_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    js->console[0] = '\0';
    size_t used = 0;
    for (int i = 0; i < argc; i++) {
        JSValue text = JS_ToString(ctx, argv[i]);
        const char *part = JS_ToCString(ctx, text);
        if (part != NULL) {
            int written = snprintf(js->console + used, sizeof(js->console) - used, "%s%s",
                                   i > 0 ? " " : "", part);
            if (written > 0) used += (size_t)written;
            if (used >= sizeof(js->console)) used = sizeof(js->console) - 1;
            JS_FreeCString(ctx, part);
        }
        JS_FreeValue(ctx, text);
    }
    return JS_UNDEFINED;
}

static JSValue js_performance_now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    return JS_NewFloat64(ctx, js != NULL ? js->now_ms : 0.0);
}

static void release_callback(JSContext *ctx, KuiJsCallback *callback) {
    if (!callback || --callback->refs != 0) return;
    for (int i = 0; i < callback->argc; i++) JS_FreeValue(ctx, callback->argv[i]);
    JS_FreeValue(ctx, callback->function);
    js_free(ctx, callback);
}

static JSValue js_idle_time_remaining(JSContext *ctx, JSValueConst this_val,
                                      int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    return JS_NewFloat64(ctx, js != NULL && js->idle_remaining_ms > 0.0
                                  ? js->idle_remaining_ms : 0.0);
}

static JSValue js_schedule(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int kind) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (!argc || !JS_IsFunction(ctx, argv[0])) return JS_ThrowTypeError(ctx, "Expected a callback function");
    bool timer_task = kind == JS_TIMEOUT || kind == JS_INTERVAL;
    int32_t delay = 0;
    /* Coercing delay can itself call script and schedule another timer. */
    if (timer_task && argc > 1 && JS_ToInt32(ctx, &delay, argv[1]) < 0) return JS_EXCEPTION;
    KuiJsTimer *timer = alloc_timer(js);
    if (!timer || js->next_timer_id >= INT64_C(9007199254740991))
        return JS_ThrowRangeError(ctx, "Callback limit reached");
    int nargs = timer_task && argc > 2 ? argc - 2 : 0;
    KuiJsCallback *cb = js_malloc(ctx, sizeof(*cb) + (size_t)nargs * sizeof(JSValue));
    if (!cb) return JS_EXCEPTION;
    cb->refs = 1;
    cb->function = JS_DupValue(ctx, argv[0]);
    cb->argc = nargs;
    for (int i = 0; i < nargs; i++) cb->argv[i] = JS_DupValue(ctx, argv[i + 2]);
    timer->id = ++js->next_timer_id;
    if (js->timer_depth >= 5 && delay < 4.0) delay = 4.0;
    timer->interval = delay > 0 ? delay : 0;
    timer->due = js->now_ms + (kind == JS_IDLE ? 1 : timer->interval);
    timer->kind = (TimerKind)kind;
    timer->callback = cb;
    return JS_NewInt64(ctx, timer->id);
}

static JSValue js_cancel_callback(JSContext *ctx, JSValueConst this_val, int argc,
                                  JSValueConst *argv, int kind) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    int64_t id;
    if (!argc) return JS_UNDEFINED;
    if (JS_ToInt64(ctx, &id, argv[0]) < 0) return JS_EXCEPTION;
    for (int i = 0; i < js->timer_count; i++) {
        KuiJsTimer *timer = &js->timers[i];
        if (timer->id != id || !timer->callback) continue;
        if (timer->kind == (TimerKind)kind || (kind == JS_TIMEOUT && timer->kind == JS_INTERVAL)) {
            release_callback(ctx, timer->callback);
            timer->callback = NULL;
        }
        break;
    }
    return JS_UNDEFINED;
}

static bool listener_callback(JSContext *ctx, JSValue value) {
    if (JS_IsFunction(ctx, value)) return true;
    if (!JS_IsObject(value)) return false;
    JSValue handler = JS_GetPropertyStr(ctx, value, "handleEvent");
    bool ok = JS_IsFunction(ctx, handler);
    JS_FreeValue(ctx, handler);
    return ok;
}

static void listener_options(JSContext *ctx, JSValueConst value, bool *capture,
                             bool *once, bool *passive) {
    *capture = *once = *passive = false;
    if (!JS_IsObject(value)) {
        if (!JS_IsUndefined(value)) *capture = JS_ToBool(ctx, value) > 0;
        return;
    }
    JSValue item = JS_GetPropertyStr(ctx, value, "capture");
    *capture = JS_ToBool(ctx, item) > 0;
    JS_FreeValue(ctx, item);
    item = JS_GetPropertyStr(ctx, value, "once");
    *once = JS_ToBool(ctx, item) > 0;
    JS_FreeValue(ctx, item);
    item = JS_GetPropertyStr(ctx, value, "passive");
    *passive = JS_ToBool(ctx, item) > 0;
    JS_FreeValue(ctx, item);
}

static void remove_listener_at(KuiJs *js, int index) {
    JS_FreeValue(js->context, js->listeners[index].function);
    for (int i = index; i + 1 < js->listener_count; i++) js->listeners[i] = js->listeners[i + 1];
    js->listener_count--;
}

static JSValue add_listener(KuiJs *js, KuiDomNode *node, JSContext *ctx,
                            int argc, JSValueConst *argv, int target_kind) {
    if (node == NULL || argc < 2 || !listener_callback(ctx, argv[1]))
        return JS_UNDEFINED;
    const char *event = JS_ToCString(ctx, argv[0]);
    if (event == NULL) return JS_EXCEPTION;
    if (strlen(event) >= KUI_JS_EVENT_NAME) {
        JS_FreeCString(ctx, event);
        return JS_ThrowRangeError(ctx, "event type name is too long");
    }
    bool capture = false, once = false, passive = false;
    if (argc > 2) listener_options(ctx, argv[2], &capture, &once, &passive);
    for (int i = 0; i < js->listener_count; i++) {
        const KuiJsListener *listener = &js->listeners[i];
        if (listener->node == node && listener->target_kind == target_kind &&
            listener->capture == capture && strcmp(listener->event, event) == 0 &&
            JS_IsEqual(ctx, listener->function, argv[1]) > 0) {
            JS_FreeCString(ctx, event);
            return JS_UNDEFINED;
        }
    }
    if (js->listener_count >= KUI_JS_MAX_LISTENERS) {
        JS_FreeCString(ctx, event);
        return JS_ThrowRangeError(ctx, "listener limit reached");
    }
    KuiJsListener *listener = &js->listeners[js->listener_count++];
    listener->node = node;
    listener->id = ++js->next_listener_id;
    listener->capture = capture;
    listener->once = once;
    listener->passive = passive;
    listener->target_kind = target_kind;
    snprintf(listener->event, sizeof(listener->event), "%s", event);
    listener->function = JS_DupValue(ctx, argv[1]);
    JS_FreeCString(ctx, event);
    return JS_UNDEFINED;
}

static JSValue remove_listener(KuiJs *js, KuiDomNode *node, JSContext *ctx,
                               int argc, JSValueConst *argv, int target_kind) {
    if (node == NULL || argc < 2) return JS_UNDEFINED;
    const char *event = JS_ToCString(ctx, argv[0]);
    if (event == NULL) return JS_EXCEPTION;
    bool capture = false, once = false, passive = false;
    if (argc > 2) listener_options(ctx, argv[2], &capture, &once, &passive);
    (void)once; (void)passive;
    for (int i = 0; i < js->listener_count; i++) {
        KuiJsListener *listener = &js->listeners[i];
        if (listener->node == node && listener->target_kind == target_kind &&
            listener->capture == capture && strcmp(listener->event, event) == 0 &&
            JS_IsEqual(ctx, listener->function, argv[1]) > 0) {
            remove_listener_at(js, i);
            break;
        }
    }
    JS_FreeCString(ctx, event);
    return JS_UNDEFINED;
}

static JSValue js_add_event_listener(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    return add_listener(js, node_arg(ctx, this_val), ctx, argc, argv, 0);
}

static JSValue js_document_add_event_listener(JSContext *ctx, JSValueConst this_val,
                                              int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    return add_listener(js, js->root, ctx, argc, argv, 1);
}

static JSValue js_window_add_event_listener(JSContext *ctx, JSValueConst this_val,
                                            int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    return add_listener(js, js->root, ctx, argc, argv, 2);
}

static JSValue js_remove_event_listener(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    return remove_listener(js, node_arg(ctx, this_val), ctx, argc, argv, 0);
}

static JSValue js_document_remove_event_listener(JSContext *ctx, JSValueConst this_val,
                                                 int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    return remove_listener(js, js->root, ctx, argc, argv, 1);
}

static JSValue js_window_remove_event_listener(JSContext *ctx, JSValueConst this_val,
                                               int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    return remove_listener(js, js->root, ctx, argc, argv, 2);
}

static JSValue js_focus(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node != NULL) {
        kui_dom_clear_focus(js->dom, node);
        kui_js_dispatch(js, node, "focus");
    }
    return JS_UNDEFINED;
}

static JSValue js_blur(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node != NULL) {
        kui_dom_set_state(js->dom, node, "focus", false);
        kui_js_dispatch(js, node, "blur");
    }
    return JS_UNDEFINED;
}

static JSValue js_click(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL) return JS_UNDEFINED;
    for (const KuiJsClick *click = js->click; click != NULL; click = click->previous)
        if (click->node == node) return JS_UNDEFINED;
    KuiJsClick click = {node, js->click};
    js->click = &click;
    kui_js_dispatch(js, node, "click");
    js->click = click.previous;
    return JS_UNDEFINED;
}

static void define_element(KuiJs *js, JSValue object) {
    JSContext *ctx = js->context;
    JS_SetPropertyStr(ctx, object, "getAttribute", JS_NewCFunction(ctx, js_get_attribute, "getAttribute", 1));
    JS_SetPropertyStr(ctx, object, "setAttribute", JS_NewCFunction(ctx, js_set_attribute, "setAttribute", 2));
    JS_SetPropertyStr(ctx, object, "removeAttribute", JS_NewCFunction(ctx, js_remove_attribute, "removeAttribute", 1));
    JS_SetPropertyStr(ctx, object, "matches", JS_NewCFunction(ctx, js_matches, "matches", 1));
    JS_SetPropertyStr(ctx, object, "closest", JS_NewCFunction(ctx, js_closest, "closest", 1));
    JS_SetPropertyStr(ctx, object, "removeChild", JS_NewCFunction(ctx, js_remove_child, "removeChild", 1));
    JS_SetPropertyStr(ctx, object, "insertBefore", JS_NewCFunction(ctx, js_insert_before, "insertBefore", 2));
    JS_SetPropertyStr(ctx, object, "hasAttribute", JS_NewCFunction(ctx, js_has_attribute, "hasAttribute", 1));
    JS_SetPropertyStr(ctx, object, "appendChild", JS_NewCFunction(ctx, js_append_child, "appendChild", 1));
    JS_SetPropertyStr(ctx, object, "remove", JS_NewCFunction(ctx, js_remove, "remove", 0));
    JS_SetPropertyStr(ctx, object, "querySelector", JS_NewCFunction(ctx, js_element_query, "querySelector", 1));
    JS_SetPropertyStr(ctx, object, "querySelectorAll",
                      JS_NewCFunction(ctx, js_element_query_all, "querySelectorAll", 1));
    JS_SetPropertyStr(ctx, object, "addEventListener",
                      JS_NewCFunction(ctx, js_add_event_listener, "addEventListener", 3));
    JS_SetPropertyStr(ctx, object, "removeEventListener",
                      JS_NewCFunction(ctx, js_remove_event_listener, "removeEventListener", 3));
    JS_SetPropertyStr(ctx, object, "dispatchEvent",
                      JS_NewCFunction(ctx, js_element_dispatch_event, "dispatchEvent", 1));
    JS_SetPropertyStr(ctx, object, "click", JS_NewCFunction(ctx, js_click, "click", 0));
    JS_SetPropertyStr(ctx, object, "focus", JS_NewCFunction(ctx, js_focus, "focus", 0));
    JS_SetPropertyStr(ctx, object, "blur", JS_NewCFunction(ctx, js_blur, "blur", 0));
    define_accessor(ctx, object, "textContent",
        JS_NewCFunction(ctx, js_get_text, "textContent", 0),
        JS_NewCFunction(ctx, js_set_text, "textContent", 1), 0);
    define_accessor(ctx, object, "innerHTML",
        JS_NewCFunction(ctx, js_get_inner_html, "innerHTML", 0),
        JS_NewCFunction(ctx, js_set_inner_html, "innerHTML", 1), 0);
    define_accessor(ctx, object, "innerText",
        JS_NewCFunction(ctx, js_get_text, "innerText", 0),
        JS_NewCFunction(ctx, js_set_text, "innerText", 1), 0);
    define_accessor(ctx, object, "value",
        JS_NewCFunction(ctx, js_get_text, "value", 0),
        JS_NewCFunction(ctx, js_set_text, "value", 1), 0);
    define_accessor(ctx, object, "tagName",
        JS_NewCFunction(ctx, js_get_tag, "tagName", 0), JS_UNDEFINED, 0);
    define_accessor(ctx, object, "id",
        JS_NewCFunction(ctx, js_get_id, "id", 0),
        JS_NewCFunction(ctx, js_set_id, "id", 1), 0);
    define_accessor(ctx, object, "className",
        JS_NewCFunction(ctx, js_get_class_name, "className", 0),
        JS_NewCFunction(ctx, js_set_class_name, "className", 1), 0);
    define_accessor(ctx, object, "classList",
        JS_NewCFunction(ctx, js_get_class_list, "classList", 0), JS_UNDEFINED, 0);
    define_accessor(ctx, object, "parentElement",
        JS_NewCFunction(ctx, js_element_parent, "parentElement", 0), JS_UNDEFINED, 0);
    define_accessor(ctx, object, "firstElementChild",
        JS_NewCFunction(ctx, js_element_first_child, "firstElementChild", 0), JS_UNDEFINED, 0);
    define_accessor(ctx, object, "nextElementSibling",
        JS_NewCFunction(ctx, js_element_next_sibling, "nextElementSibling", 0), JS_UNDEFINED, 0);
    define_accessor(ctx, object, "children",
        JS_NewCFunction(ctx, js_element_children, "children", 0), JS_UNDEFINED, 0);
    define_accessor(ctx, object, "style",
        JS_NewCFunction(ctx, js_get_style, "style", 0), JS_UNDEFINED, 0);
}

static JSValue wrap_element(KuiJs *js, KuiDomNode *node) {
    return cached_node_object(js, node, js->element_class, js->elements);
}

static JSValue js_document_query(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (argc < 1) return JS_NULL;
    const char *selector = JS_ToCString(ctx, argv[0]);
    if (selector == NULL) return JS_EXCEPTION;
    KuiDomNode *found = kui_dom_query(js->dom, js->root, selector);
    JS_FreeCString(ctx, selector);
    return found != NULL ? wrap_element(js, found) : JS_NULL;
}

static void collect_matches(KuiJs *js, KuiDomNode *node, const char *selector,
                            JSValue array, uint32_t *index) {
    for (KuiDomNode *it = node; it != NULL; it = kui_dom_next_sibling(it)) {
        int specificity = 0;
        if (!kui_dom_is_text(it) && kui_dom_matches_selector(it, selector, &specificity)) {
            JS_SetPropertyUint32(js->context, array, (*index)++, wrap_element(js, it));
        }
        collect_matches(js, kui_dom_first_child(it), selector, array, index);
    }
}

static JSValue js_document_query_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    JSValue array = JS_NewArray(ctx);
    if (argc < 1) return array;
    const char *selector = JS_ToCString(ctx, argv[0]);
    if (selector == NULL) { JS_FreeValue(ctx, array); return JS_EXCEPTION; }
    uint32_t index = 0;
    collect_matches(js, js->root, selector, array, &index);
    JS_FreeCString(ctx, selector);
    return array;
}

static JSValue js_element_query_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    JSValue array = JS_NewArray(ctx);
    if (node == NULL || argc < 1) return array;
    const char *selector = JS_ToCString(ctx, argv[0]);
    if (selector == NULL) { JS_FreeValue(ctx, array); return JS_EXCEPTION; }
    uint32_t index = 0;
    collect_matches(js, kui_dom_first_child(node), selector, array, &index);
    JS_FreeCString(ctx, selector);
    return array;
}

static JSValue js_document_element(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    KuiJs *js = JS_GetContextOpaque(ctx);
    return js->root != NULL ? wrap_element(js, js->root) : JS_NULL;
}

static JSValue js_document_get_id(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (argc < 1) return JS_NULL;
    const char *id = JS_ToCString(ctx, argv[0]);
    if (id == NULL) return JS_EXCEPTION;
    char selector[128];
    snprintf(selector, sizeof(selector), "#%s", id);
    KuiDomNode *found = kui_dom_query(js->dom, js->root, selector);
    JS_FreeCString(ctx, id);
    return found != NULL ? wrap_element(js, found) : JS_NULL;
}

static JSValue js_document_create(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (argc < 1) return JS_NULL;
    const char *tag = JS_ToCString(ctx, argv[0]);
    if (tag == NULL) return JS_EXCEPTION;
    KuiDomNode *node = kui_dom_element(js->dom, tag);
    JS_FreeCString(ctx, tag);
    return node != NULL ? wrap_element(js, node) : JS_NULL;
}

static JSValue js_document_create_text(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (argc < 1) return JS_NULL;
    const char *text = JS_ToCString(ctx, argv[0]);
    if (text == NULL) return JS_EXCEPTION;
    KuiDomNode *node = kui_dom_text(js->dom, text);
    JS_FreeCString(ctx, text);
    return node != NULL ? wrap_element(js, node) : JS_NULL;
}

static int interrupt_handler(JSContext *context, void *opaque) {
    (void)context;
    KuiJs *js = opaque;
    if (js->budget > 0 && ++js->steps > js->budget) {
        js->aborted = true;
        return 1;
    }
    return 0;
}

static JSValue js_queue_microtask(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);

static KuiJsObserver *observer_arg(JSContext *ctx, JSValueConst value) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    int32_t id = -1;
    if (js == NULL || JS_ToInt32(ctx, &id, value) || id < 0 || id >= KUI_JS_MAX_OBSERVERS)
        return NULL;
    return &js->observers[id];
}

static JSValue js_mutation_create(JSContext *ctx, JSValueConst this_val,
                                  int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (js == NULL || argc < 1) return JS_NewInt32(ctx, -1);
    for (int i = 0; i < KUI_JS_MAX_OBSERVERS; i++) {
        KuiJsObserver *observer = &js->observers[i];
        if (observer->active || !JS_IsUndefined(observer->callback)) continue;
        observer->callback = JS_DupValue(ctx, argv[0]);
        observer->self = JS_UNDEFINED;
        observer->target = NULL;
        observer->active = false;
        return JS_NewInt32(ctx, i);
    }
    return JS_NewInt32(ctx, -1);
}

static JSValue js_mutation_bind(JSContext *ctx, JSValueConst this_val,
                                int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_UNDEFINED;
    KuiJsObserver *observer = observer_arg(ctx, argv[0]);
    if (observer != NULL) {
        JS_FreeValue(ctx, observer->self);
        observer->self = JS_DupValue(ctx, argv[1]);
    }
    return JS_UNDEFINED;
}

static JSValue js_mutation_observe(JSContext *ctx, JSValueConst this_val,
                                   int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_UNDEFINED;
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiJsObserver *observer = observer_arg(ctx, argv[0]);
    KuiDomNode *target = js != NULL ? (KuiDomNode *)JS_GetOpaque(argv[1], js->element_class) : NULL;
    if (observer == NULL || target == NULL) return JS_UNDEFINED;
    observer->target = target;
    observer->child_list = false;
    observer->attributes = false;
    observer->character_data = false;
    observer->subtree = false;
    JSValue options = argv[2];
    if (JS_IsObject(options)) {
        JSValue item = JS_GetPropertyStr(ctx, options, "childList");
        observer->child_list = JS_ToBool(ctx, item) > 0; JS_FreeValue(ctx, item);
        item = JS_GetPropertyStr(ctx, options, "attributes");
        observer->attributes = JS_ToBool(ctx, item) > 0; JS_FreeValue(ctx, item);
        item = JS_GetPropertyStr(ctx, options, "characterData");
        observer->character_data = JS_ToBool(ctx, item) > 0; JS_FreeValue(ctx, item);
        item = JS_GetPropertyStr(ctx, options, "subtree");
        observer->subtree = JS_ToBool(ctx, item) > 0; JS_FreeValue(ctx, item);
    }
    observer->active = true;
    return JS_UNDEFINED;
}

static JSValue js_mutation_disconnect(JSContext *ctx, JSValueConst this_val,
                                      int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_UNDEFINED;
    KuiJsObserver *observer = observer_arg(ctx, argv[0]);
    if (observer != NULL) observer->active = false;
    return JS_UNDEFINED;
}

static JSValue js_mutation_take(JSContext *ctx, JSValueConst this_val,
                                int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewArray(ctx);
}

static JSValue js_clipboard_write(JSContext *ctx, JSValueConst this_val,
                                  int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_FALSE;
    const char *text = JS_ToCString(ctx, argv[0]);
    if (text == NULL) return JS_EXCEPTION;
    bool ok = kui_clipboard_set(text);
    JS_FreeCString(ctx, text);
    return JS_NewBool(ctx, ok);
}

static JSValue js_clipboard_read(JSContext *ctx, JSValueConst this_val,
                                 int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewString(ctx, kui_clipboard_get());
}

KuiJs *kui_js_create(KuiDom *dom) {
    KuiJs *js = calloc(1, sizeof(*js));
    if (js == NULL) return NULL;
    js->dom = dom;
    js->root = kui_dom_root(dom);
    js->budget = 2000000;
    js->runtime = JS_NewRuntime();
    if (js->runtime == NULL) { free(js); return NULL; }
    JS_SetMemoryLimit(js->runtime, 32 * 1024 * 1024);
    JS_SetMaxStackSize(js->runtime, 1024 * 1024);
    JS_SetInterruptHandler(js->runtime, interrupt_handler, js);
    js->context = JS_NewContext(js->runtime);
    if (js->context == NULL) { JS_FreeRuntime(js->runtime); free(js); return NULL; }
    JS_SetContextOpaque(js->context, js);
    js->elements = JS_NewObjectProto(js->context, JS_NULL);
    js->inline_styles = JS_NewObjectProto(js->context, JS_NULL);
    js->class_lists = JS_NewObjectProto(js->context, JS_NULL);

    JS_NewClassID(js->runtime, &js->element_class);
    JSClassDef element_def = { .class_name = "Element" };
    JS_NewClass(js->runtime, js->element_class, &element_def);
    JSValue element_proto = JS_NewObject(js->context);
    define_element(js, element_proto);
    JS_SetClassProto(js->context, js->element_class, element_proto);
    JS_NewClassID(js->runtime, &js->list_class);
    JSClassDef list_def = { .class_name = "DOMTokenList" };
    JS_NewClass(js->runtime, js->list_class, &list_def);
    JSValue list_proto = JS_NewObject(js->context);
    define_class_list(js, list_proto);
    JS_SetPropertyStr(js->context, list_proto, "add", JS_NewCFunction(js->context, js_list_add, "add", 1));
    JS_SetPropertyStr(js->context, list_proto, "remove", JS_NewCFunction(js->context, js_list_remove, "remove", 1));
    JS_SetPropertyStr(js->context, list_proto, "toggle", JS_NewCFunction(js->context, js_list_toggle, "toggle", 1));
    JS_SetPropertyStr(js->context, list_proto, "contains", JS_NewCFunction(js->context, js_list_contains, "contains", 1));
    JS_SetClassProto(js->context, js->list_class, list_proto);
    JS_NewClassID(js->runtime, &js->style_class);
    JSClassDef style_def = { .class_name = "CSSStyleDeclaration" };
    JS_NewClass(js->runtime, js->style_class, &style_def);
    JSValue style_proto = JS_NewObject(js->context);
    define_style(js, style_proto);
    JS_SetClassProto(js->context, js->style_class, style_proto);

    JSValue global = JS_GetGlobalObject(js->context);
    JSValue document = JS_NewObject(js->context);
    JS_SetPropertyStr(js->context, document, "querySelector",
                      JS_NewCFunction(js->context, js_document_query, "querySelector", 1));
    JS_SetPropertyStr(js->context, document, "querySelectorAll",
                      JS_NewCFunction(js->context, js_document_query_all, "querySelectorAll", 1));
    JS_SetPropertyStr(js->context, document, "getElementById",
                      JS_NewCFunction(js->context, js_document_get_id, "getElementById", 1));
    JS_SetPropertyStr(js->context, document, "addEventListener",
                      JS_NewCFunction(js->context, js_document_add_event_listener, "addEventListener", 3));
    JS_SetPropertyStr(js->context, document, "removeEventListener",
                      JS_NewCFunction(js->context, js_document_remove_event_listener, "removeEventListener", 3));
    JS_SetPropertyStr(js->context, document, "dispatchEvent",
                      JS_NewCFunction(js->context, js_document_dispatch_event, "dispatchEvent", 1));
    JS_SetPropertyStr(js->context, document, "readyState", JS_NewString(js->context, "complete"));
    JS_SetPropertyStr(js->context, document, "createElement",
                      JS_NewCFunction(js->context, js_document_create, "createElement", 1));
    JS_SetPropertyStr(js->context, document, "createTextNode",
                      JS_NewCFunction(js->context, js_document_create_text, "createTextNode", 1));
    KuiDomNode *body = NULL;
    for (KuiDomNode *it = kui_dom_first_child(js->root); it != NULL; it = kui_dom_next_sibling(it)) {
        if (strcmp(kui_dom_tag(it), "body") == 0) { body = it; break; }
    }
    if (js->root != NULL) JS_SetPropertyStr(js->context, document, "documentElement", wrap_element(js, js->root));
    define_accessor(js->context, document, "documentElement",
        JS_NewCFunction(js->context, js_document_element, "documentElement", 0), JS_UNDEFINED, 0);
    if (body != NULL) JS_SetPropertyStr(js->context, document, "body", wrap_element(js, body));
    JS_SetPropertyStr(js->context, global, "document", document);
    JS_SetPropertyStr(js->context, global, "window", JS_DupValue(js->context, global));
    JS_SetPropertyStr(js->context, global, "requestIdleCallback",
                      JS_NewCFunctionMagic(js->context, js_schedule, "requestIdleCallback", 1, JS_CFUNC_generic_magic, JS_IDLE));
    JS_SetPropertyStr(js->context, global, "cancelIdleCallback",
                      JS_NewCFunctionMagic(js->context, js_cancel_callback, "cancelIdleCallback", 1, JS_CFUNC_generic_magic, JS_IDLE));
    JS_SetPropertyStr(js->context, global, "cancelAnimationFrame",
                      JS_NewCFunctionMagic(js->context, js_cancel_callback, "cancelAnimationFrame", 1, JS_CFUNC_generic_magic, JS_FRAME));
    JSValue navigator = JS_NewObject(js->context);
    JS_SetPropertyStr(js->context, navigator, "userAgent", JS_NewString(js->context, "Kestrel"));
    JS_SetPropertyStr(js->context, navigator, "language", JS_NewString(js->context, "en-US"));
    JS_SetPropertyStr(js->context, navigator, "platform", JS_NewString(js->context, "Kestrel"));
    JS_SetPropertyStr(js->context, global, "navigator", navigator);
    JS_SetPropertyStr(js->context, global, "__kui_clipboard_write",
                      JS_NewCFunction(js->context, js_clipboard_write, "__kui_clipboard_write", 1));
    JS_SetPropertyStr(js->context, global, "__kui_clipboard_read",
                      JS_NewCFunction(js->context, js_clipboard_read, "__kui_clipboard_read", 0));
    JS_SetPropertyStr(js->context, global, "queueMicrotask",
                      JS_NewCFunction(js->context, js_queue_microtask, "queueMicrotask", 1));
    static const char prelude[] =
        "class URLSearchParams {\n"
        "  constructor(init = '') {\n"
        "    this._items = [];\n"
        "    const source = String(init).replace(/^\\?/, '');\n"
        "    if (source) for (const part of source.split('&')) {\n"
        "      if (!part) continue;\n"
        "      const eq = part.indexOf('=');\n"
        "      const key = decodeURIComponent(eq < 0 ? part : part.slice(0, eq));\n"
        "      const value = eq < 0 ? '' : decodeURIComponent(part.slice(eq + 1).replace(/\\+/g, ' '));\n"
        "      this._items.push([key, value]);\n"
        "    }\n"
        "  }\n"
        "  append(k, v) { this._items.push([String(k), String(v)]); }\n"
        "  set(k, v) { this.delete(k); this.append(k, v); }\n"
        "  get(k) { const hit = this._items.find((item) => item[0] === String(k)); return hit ? hit[1] : null; }\n"
        "  getAll(k) { return this._items.filter((item) => item[0] === String(k)).map((item) => item[1]); }\n"
        "  has(k, v) { const key = String(k); const checkValue = arguments.length > 1 && v !== undefined;\n"
        "    return this._items.some((item) => item[0] === key && (!checkValue || item[1] === String(v))); }\n"
        "  delete(k, v) { const key = String(k); const checkValue = arguments.length > 1 && v !== undefined;\n"
        "    this._items = this._items.filter((item) => item[0] !== key || (checkValue && item[1] !== String(v))); }\n"
        "  sort() { this._items.sort((a, b) => a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0); }\n"
        "  toString() { return this._items.map((item) => encodeURIComponent(item[0]) + '=' + encodeURIComponent(item[1])).join('&'); }\n"
        "}\n"
        "globalThis.URLSearchParams = URLSearchParams;\n"
        "globalThis.btoa = (text) => { let out = ''; const s = String(text); for (let i = 0; i < s.length; i += 3) {\n"
        "  const a = s.charCodeAt(i) & 255, b = i + 1 < s.length ? s.charCodeAt(i + 1) & 255 : 0, c = i + 2 < s.length ? s.charCodeAt(i + 2) & 255 : 0;\n"
        "  const n = (a << 16) | (b << 8) | c; out += 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'[(n >> 18) & 63] + 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'[(n >> 12) & 63] + (i + 1 < s.length ? 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'[(n >> 6) & 63] : '=') + (i + 2 < s.length ? 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'[n & 63] : '='); } return out; };\n"
        "globalThis.atob = (text) => { const alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; let out = ''; const s = String(text).replace(/=+$/, ''); for (let i = 0; i < s.length; i += 4) { const chunk = s.slice(i, i + 4); const n = (alphabet.indexOf(chunk[0]) << 18) | (alphabet.indexOf(chunk[1]) << 12) | ((alphabet.indexOf(chunk[2]) & 63) << 6) | (alphabet.indexOf(chunk[3]) & 63); out += String.fromCharCode((n >> 16) & 255); if (chunk.length > 2) out += String.fromCharCode((n >> 8) & 255); if (chunk.length > 3) out += String.fromCharCode(n & 255); } return out; };\n"
        "globalThis.structuredClone = (value) => JSON.parse(JSON.stringify(value));\n"
        "navigator.clipboard = {\n"
        "  writeText(text) { return Promise.resolve(__kui_clipboard_write(String(text))); },\n"
        "  readText() { return Promise.resolve(__kui_clipboard_read()); }\n"
        "};\n";
    JSValue prelude_result = JS_Eval(js->context, prelude, sizeof(prelude) - 1, "kestrel-builtins.js", JS_EVAL_TYPE_GLOBAL);
    JS_FreeValue(js->context, prelude_result);
    /* Event, CustomEvent, EventTarget and DOMException. Native events take Event.prototype
     * as their prototype, so instanceof Event holds for every event the engine creates. */
    static const char events_shim[] =
        "(() => {\n"
        "class DOMException extends Error {\n"
        "  constructor(message = '', name = 'Error') {\n"
        "    super(message);\n"
        "    Object.defineProperty(this, 'name', {value: String(name), writable: true, configurable: true});\n"
        "  }\n"
        "}\n"
        "class Event {\n"
        "  constructor(type, init) {\n"
        "    if (arguments.length < 1) throw new TypeError('Event needs a type argument');\n"
        "    const options = init == null ? {} : init;\n"
        "    this.type = String(type);\n"
        "    this.bubbles = Boolean(options.bubbles);\n"
        "    this.cancelable = Boolean(options.cancelable);\n"
        "    this.composed = Boolean(options.composed);\n"
        "    this.defaultPrevented = false;\n"
        "    this.target = null;\n"
        "    this.currentTarget = null;\n"
        "    this.eventPhase = 0;\n"
        "    this.isTrusted = false;\n"
        "    this.timeStamp = performance.now();\n"
        "    this.__stopped = false;\n"
        "    this.__immediate = false;\n"
        "    this.__prevented = false;\n"
        "    this.__passive = false;\n"
        "    this.__dispatching = false;\n"
        "  }\n"
        "  preventDefault() {\n"
        "    if (this.cancelable && !this.__passive) { this.__prevented = true; this.defaultPrevented = true; }\n"
        "  }\n"
        "  stopPropagation() { this.__stopped = true; }\n"
        "  stopImmediatePropagation() { this.__stopped = true; this.__immediate = true; }\n"
        "}\n"
        "Event.NONE = 0;\n"
        "Event.CAPTURING_PHASE = 1;\n"
        "Event.AT_TARGET = 2;\n"
        "Event.BUBBLING_PHASE = 3;\n"
        "class CustomEvent extends Event {\n"
        "  constructor(type, init) {\n"
        "    super(type, init);\n"
        "    this.detail = init != null && init.detail !== undefined ? init.detail : null;\n"
        "  }\n"
        "}\n"
        "const records = new WeakMap();\n"
        "const recordsOf = (target) => {\n"
        "  if (!records.has(target)) records.set(target, new Map());\n"
        "  return records.get(target);\n"
        "};\n"
        "const captureOf = (options) => typeof options === 'boolean' ? options : Boolean(options && options.capture);\n"
        "class EventTarget {\n"
        "  addEventListener(type, callback, options) {\n"
        "    if (callback == null) return;\n"
        "    const name = String(type), capture = captureOf(options), table = recordsOf(this);\n"
        "    if (!table.has(name)) table.set(name, []);\n"
        "    const list = table.get(name);\n"
        "    if (list.some((entry) => entry.callback === callback && entry.capture === capture)) return;\n"
        "    const object = typeof options === 'object' && options !== null;\n"
        "    list.push({callback, capture, once: object && Boolean(options.once), passive: object && Boolean(options.passive)});\n"
        "  }\n"
        "  removeEventListener(type, callback, options) {\n"
        "    const list = recordsOf(this).get(String(type));\n"
        "    if (list === undefined) return;\n"
        "    const capture = captureOf(options);\n"
        "    const index = list.findIndex((entry) => entry.callback === callback && entry.capture === capture);\n"
        "    if (index >= 0) list.splice(index, 1);\n"
        "  }\n"
        "  dispatchEvent(event) {\n"
        "    if (!(event instanceof Event)) throw new TypeError('dispatchEvent parameter 1 is not of type Event');\n"
        "    if (event.__dispatching) throw new DOMException('The event is already being dispatched', 'InvalidStateError');\n"
        "    const list = recordsOf(this).get(event.type) || [];\n"
        "    const ordered = list.filter((entry) => entry.capture).concat(list.filter((entry) => !entry.capture));\n"
        "    event.target = this;\n"
        "    event.__dispatching = true;\n"
        "    event.eventPhase = 2;\n"
        "    try {\n"
        "      for (const entry of ordered) {\n"
        "        if (!list.includes(entry)) continue;\n"
        "        if (entry.once) list.splice(list.indexOf(entry), 1);\n"
        "        event.currentTarget = this;\n"
        "        event.__passive = entry.passive;\n"
        "        try {\n"
        "          if (typeof entry.callback === 'function') entry.callback.call(this, event);\n"
        "          else if (entry.callback && typeof entry.callback.handleEvent === 'function') entry.callback.handleEvent(event);\n"
        "        } catch (error) {\n"
        "          __kui_report_error(error);\n"
        "        }\n"
        "        if (event.__immediate) break;\n"
        "      }\n"
        "    } finally {\n"
        "      event.__dispatching = false; event.__stopped = false; event.__immediate = false;\n"
        "      event.__passive = false; event.currentTarget = null; event.eventPhase = 0;\n"
        "    }\n"
        "    return !event.defaultPrevented;\n"
        "  }\n"
        "}\n"
        "globalThis.DOMException = DOMException;\n"
        "globalThis.Event = Event;\n"
        "globalThis.CustomEvent = CustomEvent;\n"
        "globalThis.EventTarget = EventTarget;\n"
        "})();\n";
    JSValue events_result = JS_Eval(js->context, events_shim, sizeof(events_shim) - 1, "kestrel-events.js",
                                    JS_EVAL_TYPE_GLOBAL);
    JS_FreeValue(js->context, events_result);
    js->event_ctor = JS_GetPropertyStr(js->context, global, "Event");
    js->event_proto = JS_GetPropertyStr(js->context, js->event_ctor, "prototype");
    /* The fetch surface loads on first use: until then its names are accessors (see fetch_lazy). */
    JS_SetPropertyStr(js->context, global, "__kui_fetch_load",
                      JS_NewCFunction(js->context, js_fetch_load, "__kui_fetch_load", 0));
    JSValue fetch_lazy_result = JS_Eval(js->context, fetch_lazy, sizeof(fetch_lazy) - 1,
                                        "kestrel-fetch-lazy.js", JS_EVAL_TYPE_GLOBAL);
    JS_FreeValue(js->context, fetch_lazy_result);
    JS_SetPropertyStr(js->context, global, "getComputedStyle",
                      JS_NewCFunction(js->context, js_get_computed_style, "getComputedStyle", 1));
    JS_SetPropertyStr(js->context, global, "addEventListener",
                      JS_NewCFunction(js->context, js_window_add_event_listener, "addEventListener", 3));
    JS_SetPropertyStr(js->context, global, "removeEventListener",
                      JS_NewCFunction(js->context, js_window_remove_event_listener, "removeEventListener", 3));
    JS_SetPropertyStr(js->context, global, "dispatchEvent",
                      JS_NewCFunction(js->context, js_window_dispatch_event, "dispatchEvent", 1));
    JS_SetPropertyStr(js->context, global, "__kui_report_error",
                      JS_NewCFunction(js->context, js_report_error, "__kui_report_error", 1));
    JSValue console = JS_NewObject(js->context);
    JS_SetPropertyStr(js->context, console, "log", JS_NewCFunction(js->context, js_console_log, "log", 1));
    JS_SetPropertyStr(js->context, console, "warn", JS_NewCFunction(js->context, js_console_log, "warn", 1));
    JS_SetPropertyStr(js->context, console, "error", JS_NewCFunction(js->context, js_console_log, "error", 1));
    JS_SetPropertyStr(js->context, global, "console", console);
    JSValue performance = JS_NewObject(js->context);
    JS_SetPropertyStr(js->context, performance, "now",
                      JS_NewCFunction(js->context, js_performance_now, "now", 0));
    JS_SetPropertyStr(js->context, global, "performance", performance);
    JS_SetPropertyStr(js->context, global, "setTimeout",
                      JS_NewCFunctionMagic(js->context, js_schedule, "setTimeout", 2, JS_CFUNC_generic_magic, JS_TIMEOUT));
    JS_SetPropertyStr(js->context, global, "setInterval",
                      JS_NewCFunctionMagic(js->context, js_schedule, "setInterval", 2, JS_CFUNC_generic_magic, JS_INTERVAL));
    JS_SetPropertyStr(js->context, global, "clearInterval",
                      JS_NewCFunctionMagic(js->context, js_cancel_callback, "clearInterval", 1, JS_CFUNC_generic_magic, JS_TIMEOUT));
    JS_SetPropertyStr(js->context, global, "clearTimeout",
                      JS_NewCFunctionMagic(js->context, js_cancel_callback, "clearTimeout", 1, JS_CFUNC_generic_magic, JS_TIMEOUT));
    JS_SetPropertyStr(js->context, global, "requestAnimationFrame",
                      JS_NewCFunctionMagic(js->context, js_schedule, "requestAnimationFrame", 1, JS_CFUNC_generic_magic, JS_FRAME));
    JS_SetPropertyStr(js->context, global, "localStorage", make_storage(js, false));
    JS_SetPropertyStr(js->context, global, "sessionStorage", make_storage(js, true));
    JS_SetPropertyStr(js->context, global, "__kui_mutation_create",
                      JS_NewCFunction(js->context, js_mutation_create, "__kui_mutation_create", 1));
    JS_SetPropertyStr(js->context, global, "__kui_mutation_bind",
                      JS_NewCFunction(js->context, js_mutation_bind, "__kui_mutation_bind", 2));
    JS_SetPropertyStr(js->context, global, "__kui_mutation_observe",
                      JS_NewCFunction(js->context, js_mutation_observe, "__kui_mutation_observe", 3));
    JS_SetPropertyStr(js->context, global, "__kui_mutation_disconnect",
                      JS_NewCFunction(js->context, js_mutation_disconnect, "__kui_mutation_disconnect", 1));
    JS_SetPropertyStr(js->context, global, "__kui_mutation_take",
                      JS_NewCFunction(js->context, js_mutation_take, "__kui_mutation_take", 1));
    JS_FreeValue(js->context, global);
    for (int i = 0; i < KUI_JS_MAX_OBSERVERS; i++) {
        js->observers[i].active = false;
        js->observers[i].target = NULL;
        js->observers[i].callback = JS_UNDEFINED;
        js->observers[i].self = JS_UNDEFINED;
    }
    const char observer_shim[] =
        "class MutationObserver {\n"
        "  constructor(callback) { this.__id = __kui_mutation_create(callback); __kui_mutation_bind(this.__id, this); }\n"
        "  observe(target, options = {}) { __kui_mutation_observe(this.__id, target, options); }\n"
        "  disconnect() { __kui_mutation_disconnect(this.__id); }\n"
        "  takeRecords() { return __kui_mutation_take(this.__id); }\n"
        "}\n"
        "globalThis.MutationObserver = MutationObserver;\n";
    JSValue observer_result = JS_Eval(js->context, observer_shim, sizeof(observer_shim) - 1,
                                      "kestrel-mutation.js", JS_EVAL_TYPE_GLOBAL);
    JS_FreeValue(js->context, observer_result);
    kui_dom_set_mutation_hook(js->dom, js_mutation_hook, js);

    return js;
}

void kui_js_set_viewport(KuiJs *js, int width, int height, double pixel_ratio) {
    if (js == NULL || js->context == NULL) return;
    bool changed = js->viewport_set &&
                   (width != js->viewport_width || height != js->viewport_height);
    JSValue global = JS_GetGlobalObject(js->context);
    JS_SetPropertyStr(js->context, global, "innerWidth", JS_NewInt32(js->context, width));
    JS_SetPropertyStr(js->context, global, "innerHeight", JS_NewInt32(js->context, height));
    JS_SetPropertyStr(js->context, global, "devicePixelRatio", JS_NewFloat64(js->context, pixel_ratio > 0 ? pixel_ratio : 1.0));
    JS_FreeValue(js->context, global);
    js->viewport_width = width;
    js->viewport_height = height;
    js->viewport_set = true;
    if (changed && js->root != NULL) {
        kui_js_dispatch(js, js->root, "resize");
        kui_js_dispatch(js, js->root, "orientationchange");
    }
}

void kui_js_set_storage_from_env(KuiJs *js) {
    if (js == NULL) return;
    const char *path = getenv("KUI_STORAGE_PATH");
    if (path != NULL && path[0] != '\0') kui_js_set_storage_path(js, path);
}

void kui_js_set_storage_path(KuiJs *js, const char *path) {
    if (js == NULL) return;
    snprintf(js->storage_path, sizeof(js->storage_path), "%s", path != NULL ? path : "");
    js->storage_loaded = false;
}

void kui_js_destroy(KuiJs *js) {
    if (js == NULL) return;
    kui_dom_set_mutation_hook(js->dom, NULL, NULL);
    for (int i = 0; i < KUI_JS_MAX_OBSERVERS; i++) {
        JS_FreeValue(js->context, js->observers[i].callback);
        JS_FreeValue(js->context, js->observers[i].self);
    }
    for (int i = 0; i < js->listener_count; i++) {
        JS_FreeValue(js->context, js->listeners[i].function);
    }
    for (int i = 0; i < js->timer_count; i++) {
        release_callback(js->context, js->timers[i].callback);
    }
    JS_FreeValue(js->context, js->elements);
    JS_FreeValue(js->context, js->inline_styles);
    JS_FreeValue(js->context, js->class_lists);
    JS_FreeValue(js->context, js->event_ctor);
    JS_FreeValue(js->context, js->event_proto);
    for (KuiJsFetch *node = js->fetches; node != NULL;) {
        KuiJsFetch *next = node->next;
        kui_net_abandon(node->request);
        JS_FreeValue(js->context, node->settle);
        free(node);
        node = next;
    }
    js->fetches = NULL;
    JS_FreeContext(js->context);
    JS_FreeRuntime(js->runtime);
    free(js);
}

void kui_js_set_step_budget(KuiJs *js, int steps) {
    if (js != NULL) js->budget = steps > 0 ? steps : 0;
}

static void copy_error(KuiJs *js, JSValue exception) {
    JSContext *ctx = js->context;
    JSValue message = JS_ToString(ctx, exception);
    const char *text = JS_ToCString(ctx, message);
    snprintf(js->error, sizeof(js->error), "%s", text != NULL ? text : "JavaScript error");
    JS_FreeCString(ctx, text);
    JS_FreeValue(ctx, message);
}

static JSValue microtask_job(JSContext *ctx, int argc, JSValueConst *argv) {
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_UNDEFINED;
    return JS_Call(ctx, argv[0], JS_UNDEFINED, 0, NULL);
}

static JSValue js_queue_microtask(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_UNDEFINED;
    if (JS_EnqueueJob(ctx, microtask_job, 1, argv) < 0) return JS_EXCEPTION;
    return JS_UNDEFINED;
}

static void drain_jobs(KuiJs *js) {
    if (js->script_depth != 0) return;
    js->script_depth++;
    for (int i = 0; i < 256; i++) {
        JSContext *context = NULL;
        int status = JS_ExecutePendingJob(js->runtime, &context);
        if (status == 0) break;
        if (status < 0) {
            JSValue exception = JS_GetException(context != NULL ? context : js->context);
            copy_error(js, exception);
            JS_FreeValue(context != NULL ? context : js->context, exception);
            break;
        }
    }
    js->script_depth--;
}

bool kui_js_eval(KuiJs *js, const char *source, const char *filename,
                 char *error, size_t error_capacity) {
    if (js == NULL || source == NULL) {
        if (error != NULL && error_capacity > 0) snprintf(error, error_capacity, "no runtime");
        return false;
    }
    js->result[0] = '\0';
    js->error[0] = '\0';
    js->steps = 0;
    js->aborted = false;
    js->script_depth++;
    JSValue value = JS_Eval(js->context, source, strlen(source), filename != NULL ? filename : "<eval>",
                            JS_EVAL_TYPE_GLOBAL);
    js->script_depth--;
    bool ok = !JS_IsException(value);
    if (!ok) {
        JSValue exception = JS_GetException(js->context);
        if (js->aborted) snprintf(js->error, sizeof(js->error), "script exceeded the step budget");
        else copy_error(js, exception);
        JS_FreeValue(js->context, exception);
    } else if (!JS_IsUndefined(value)) {
        JSValue text = JS_ToString(js->context, value);
        const char *string = JS_ToCString(js->context, text);
        if (string != NULL) snprintf(js->result, sizeof(js->result), "%s", string);
        JS_FreeCString(js->context, string);
        JS_FreeValue(js->context, text);
    }
    JS_FreeValue(js->context, value);
    if (!ok && error != NULL && error_capacity > 0) {
        snprintf(error, error_capacity, "%s", js->error);
    }
    if (ok) drain_jobs(js);
    return ok;
}

static void run_callbacks(KuiJs *js, TimerKind phase) {
    /* Snapshot the ready set. A callback can cancel an entry and reuse its
     * slot before we reach it. Compare its registration ID before calling. */
    struct Ready { int slot; int64_t id; double due; } ready[KUI_JS_MAX_TIMERS];
    int count = 0;
    for (int i = 0; i < js->timer_count; i++) {
        KuiJsTimer *t = &js->timers[i];
        TimerKind group = t->kind == JS_INTERVAL ? JS_TIMEOUT : t->kind;
        if (!t->callback || group != phase || t->due > js->now_ms) continue;
        int j = count++;
        while (j > 0 && (ready[j - 1].due > t->due ||
               (ready[j - 1].due == t->due && ready[j - 1].id > t->id))) {
            ready[j] = ready[j - 1];
            j--;
        }
        ready[j] = (struct Ready){i, t->id, t->due};
    }
    JSContext *ctx = js->context;
    for (int i = 0; i < count; i++) {
        KuiJsTimer *t = &js->timers[ready[i].slot];
        if (!t->callback || t->id != ready[i].id) continue;
        KuiJsCallback *cb = t->callback;
        if (t->kind == JS_INTERVAL) {
            cb->refs++;
            t->due = js->now_ms + t->interval;
        } else {
            t->callback = NULL; /* Transfer the slot's reference to this call. */
        }
        JSValue host_arg_value = JS_UNDEFINED;
        bool host_arg = phase == JS_FRAME || phase == JS_IDLE;
        if (phase == JS_IDLE) {
            js->idle_remaining_ms = 8.0;
            host_arg_value = JS_NewObject(ctx);
            JS_SetPropertyStr(ctx, host_arg_value, "timeRemaining",
                              JS_NewCFunction(ctx, js_idle_time_remaining, "timeRemaining", 0));
            JS_SetPropertyStr(ctx, host_arg_value, "didTimeout", JS_FALSE);
        } else if (phase == JS_FRAME) {
            host_arg_value = JS_NewFloat64(ctx, js->now_ms);
        }
        JSValue receiver = JS_GetGlobalObject(ctx);
        js->steps = 0;
        js->aborted = false;
        js->script_depth++;
        js->timer_depth++;
        JSValue result = JS_Call(ctx, cb->function, receiver, host_arg ? 1 : cb->argc,
                                 host_arg ? &host_arg_value : cb->argv);
        js->timer_depth--;
        js->script_depth--;
        JS_FreeValue(ctx, receiver);
        JS_FreeValue(ctx, host_arg_value);
        release_callback(ctx, cb);
        if (JS_IsException(result)) {
            JSValue exception = JS_GetException(ctx);
            copy_error(js, exception);
            JS_FreeValue(ctx, exception);
        }
        JS_FreeValue(ctx, result);
        drain_jobs(js);
    }
}

/* ---- fetch and UTF-8 bindings ------------------------------------------ */

/* Turns wire bytes into a string, reading each byte as ISO 8859-1 so no byte is lost. */
static JSValue latin1_string(JSContext *ctx, const char *bytes, size_t len) {
    size_t out_len = 0;
    for (size_t i = 0; i < len; i++) {
        out_len += (unsigned char)bytes[i] >= 0x80 ? 2 : 1;
    }
    char *text = malloc(out_len + 1);
    if (text == NULL) return JS_ThrowOutOfMemory(ctx);
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)bytes[i];
        if (c < 0x80) {
            text[o++] = (char)c;
        } else {
            text[o++] = (char)(0xc0 | (c >> 6));
            text[o++] = (char)(0x80 | (c & 0x3f));
        }
    }
    JSValue value = JS_NewStringLen(ctx, text, o);
    free(text);
    return value;
}

/* Writes one code point as UTF-8. out must have room for four bytes. */
static size_t utf8_put(unsigned char *out, uint32_t cp) {
    if (cp < 0x80) {
        out[0] = (unsigned char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (unsigned char)(0xc0 | (cp >> 6));
        out[1] = (unsigned char)(0x80 | (cp & 0x3f));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (unsigned char)(0xe0 | (cp >> 12));
        out[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3f));
        out[2] = (unsigned char)(0x80 | (cp & 0x3f));
        return 3;
    }
    out[0] = (unsigned char)(0xf0 | (cp >> 18));
    out[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3f));
    out[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3f));
    out[3] = (unsigned char)(0x80 | (cp & 0x3f));
    return 4;
}

/* Reads the sequence that starts at i. QuickJS writes a lone surrogate as three bytes,
 * so that form is accepted here. Returns the width in bytes, or 0 when the bytes at
 * i do not start a sequence. */
static size_t utf8_get(const unsigned char *in, size_t n, size_t i, uint32_t *cp) {
    unsigned char c = in[i];
    if (c < 0x80) {
        *cp = c;
        return 1;
    }
    size_t need;
    uint32_t v;
    if ((c & 0xe0) == 0xc0) {
        need = 1;
        v = c & 0x1f;
    } else if ((c & 0xf0) == 0xe0) {
        need = 2;
        v = c & 0x0f;
    } else if ((c & 0xf8) == 0xf0) {
        need = 3;
        v = c & 0x07;
    } else {
        return 0;
    }
    if (n - i <= need) return 0;
    for (size_t k = 1; k <= need; k++) {
        if ((in[i + k] & 0xc0) != 0x80) return 0;
        v = (v << 6) | (in[i + k] & 0x3f);
    }
    *cp = v;
    return need + 1;
}

/* Rewrites a QuickJS string as well-formed UTF-8. A surrogate pair becomes one code
 * point and a lone surrogate becomes U+FFFD. With out NULL, only the length is counted. */
static size_t utf8_well_formed(const unsigned char *in, size_t n, unsigned char *out) {
    size_t o = 0;
    unsigned char scratch[4];
    for (size_t i = 0; i < n;) {
        uint32_t cp = 0;
        size_t w = utf8_get(in, n, i, &cp);
        if (w == 0) {
            cp = 0xfffd;
            w = 1;
        } else if (cp >= 0xd800 && cp <= 0xdbff) {
            uint32_t low = 0;
            size_t w2 = (i + w < n) ? utf8_get(in, n, i + w, &low) : 0;
            if (w2 > 0 && low >= 0xdc00 && low <= 0xdfff) {
                cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
                w += w2;
            } else {
                cp = 0xfffd;
            }
        } else if ((cp >= 0xdc00 && cp <= 0xdfff) || cp > 0x10ffff) {
            cp = 0xfffd;
        }
        o += utf8_put(out != NULL ? out + o : scratch, cp);
        i += w;
    }
    return o;
}

/* WHATWG UTF-8 decoding: each malformed sequence becomes one U+FFFD, and a
 * truncated sequence at the end becomes one too. With out NULL, only the length is
 * counted. invalid is set when any replacement happens. */
static size_t utf8_decode_lenient(const unsigned char *in, size_t n, unsigned char *out, bool *invalid) {
    size_t o = 0;
    size_t i = 0;
    unsigned char scratch[4];
    while (i < n) {
        unsigned char c = in[i];
        if (c < 0x80) {
            if (out != NULL) out[o] = c;
            o++;
            i++;
            continue;
        }
        size_t need = 0;
        uint32_t cp = 0;
        unsigned char lower = 0x80;
        unsigned char upper = 0xbf;
        if (c >= 0xc2 && c <= 0xdf) {
            need = 1;
            cp = c & 0x1f;
        } else if (c >= 0xe0 && c <= 0xef) {
            need = 2;
            cp = c & 0x0f;
            if (c == 0xe0) lower = 0xa0;
            if (c == 0xed) upper = 0x9f;
        } else if (c >= 0xf0 && c <= 0xf4) {
            need = 3;
            cp = c & 0x07;
            if (c == 0xf0) lower = 0x90;
            if (c == 0xf4) upper = 0x8f;
        } else {
            *invalid = true;
            o += utf8_put(out != NULL ? out + o : scratch, 0xfffd);
            i++;
            continue;
        }
        i++;
        size_t seen = 0;
        bool ok = true;
        while (seen < need) {
            if (i >= n) {
                ok = false;
                break;
            }
            unsigned char b = in[i];
            if (b < lower || b > upper) {
                /* The offending byte is not consumed; it starts the next sequence. */
                ok = false;
                break;
            }
            lower = 0x80;
            upper = 0xbf;
            cp = (cp << 6) | (b & 0x3f);
            i++;
            seen++;
        }
        if (ok) {
            o += utf8_put(out != NULL ? out + o : scratch, cp);
        } else {
            *invalid = true;
            o += utf8_put(out != NULL ? out + o : scratch, 0xfffd);
        }
    }
    return o;
}

/* __kui_fetch_start(id, method, url, headers, body, redirectMode, settle) */
static JSValue js_fetch_start(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (argc < 7 || !JS_IsFunction(ctx, argv[6])) return JS_ThrowTypeError(ctx, "fetch needs a settle callback");
    int32_t id = 0;
    int32_t mode = 0;
    if (JS_ToInt32(ctx, &id, argv[0]) < 0 || JS_ToInt32(ctx, &mode, argv[5]) < 0) return JS_EXCEPTION;
    const char *method = JS_ToCString(ctx, argv[1]);
    const char *url = JS_ToCString(ctx, argv[2]);
    const char *headers = JS_ToCString(ctx, argv[3]);
    uint8_t *body = NULL;
    size_t body_len = 0;
    bool ok = method != NULL && url != NULL && headers != NULL;
    if (ok && !JS_IsUndefined(argv[4]) && !JS_IsNull(argv[4])) {
        body = JS_GetArrayBuffer(ctx, &body_len, argv[4]);
        ok = body != NULL || body_len == 0;
    }
    KuiNetRequest *request = NULL;
    if (ok) {
        KuiNetSpec spec;
        spec.method = method;
        spec.url = url;
        spec.headers = headers;
        spec.body = body;
        spec.body_length = body_len;
        spec.redirect = mode == 1 ? KUI_NET_REDIRECT_ERROR
                      : mode == 2 ? KUI_NET_REDIRECT_MANUAL
                      : KUI_NET_REDIRECT_FOLLOW;
        request = kui_net_start(&spec);
    }
    if (method != NULL) JS_FreeCString(ctx, method);
    if (url != NULL) JS_FreeCString(ctx, url);
    if (headers != NULL) JS_FreeCString(ctx, headers);
    if (!ok) return JS_EXCEPTION;
    if (request == NULL) return JS_ThrowOutOfMemory(ctx);
    KuiJsFetch *node = malloc(sizeof(*node));
    if (node == NULL) {
        kui_net_abandon(request);
        return JS_ThrowOutOfMemory(ctx);
    }
    node->next = js->fetches;
    node->id = id;
    node->request = request;
    node->settle = JS_DupValue(ctx, argv[6]);
    node->due = false;
    js->fetches = node;
    return JS_UNDEFINED;
}

/* __kui_fetch_cancel(id): drops a pending request. Its settle callback never runs. */
static JSValue js_fetch_cancel(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (argc < 1) return JS_UNDEFINED;
    int32_t id = 0;
    if (JS_ToInt32(ctx, &id, argv[0]) < 0) return JS_EXCEPTION;
    KuiJsFetch **link = &js->fetches;
    while (*link != NULL && (*link)->id != id) link = &(*link)->next;
    if (*link != NULL) {
        KuiJsFetch *node = *link;
        *link = node->next;
        kui_net_abandon(node->request);
        JS_FreeValue(ctx, node->settle);
        free(node);
    }
    return JS_UNDEFINED;
}

/* __kui_utf8_encode(string): returns the well-formed UTF-8 bytes as an ArrayBuffer. */
static JSValue js_utf8_encode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    size_t len = 0;
    const char *text = JS_ToCStringLen2(ctx, &len, argc > 0 ? argv[0] : JS_UNDEFINED, 0);
    if (text == NULL) return JS_EXCEPTION;
    size_t out_len = utf8_well_formed((const unsigned char *)text, len, NULL);
    unsigned char *out = malloc(out_len > 0 ? out_len : 1);
    if (out == NULL) {
        JS_FreeCString(ctx, text);
        return JS_ThrowOutOfMemory(ctx);
    }
    utf8_well_formed((const unsigned char *)text, len, out);
    JSValue buffer = JS_NewArrayBufferCopy(ctx, out, out_len);
    free(out);
    JS_FreeCString(ctx, text);
    return buffer;
}

/* __kui_utf8_decode(buffer, offset, length, fatal): returns the decoded string, or
 * null when fatal is set and the bytes are not valid UTF-8. */
static JSValue js_utf8_decode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowTypeError(ctx, "decode needs a buffer");
    size_t total = 0;
    uint8_t *data = JS_GetArrayBuffer(ctx, &total, argv[0]);
    if (data == NULL && total > 0) return JS_EXCEPTION;
    int64_t offset = 0;
    int64_t length = (int64_t)total;
    int fatal = 0;
    if (argc > 1 && JS_ToInt64(ctx, &offset, argv[1]) < 0) return JS_EXCEPTION;
    if (argc > 2 && JS_ToInt64(ctx, &length, argv[2]) < 0) return JS_EXCEPTION;
    if (argc > 3) fatal = JS_ToBool(ctx, argv[3]);
    if (offset < 0 || length < 0 || (uint64_t)offset > total ||
        (uint64_t)length > total - (uint64_t)offset) {
        return JS_ThrowRangeError(ctx, "view is outside the buffer");
    }
    const unsigned char *in = data != NULL ? data + offset : NULL;
    size_t n = (size_t)length;
    bool invalid = false;
    size_t out_len = n > 0 ? utf8_decode_lenient(in, n, NULL, &invalid) : 0;
    if (fatal && invalid) return JS_NULL;
    unsigned char *out = malloc(out_len > 0 ? out_len : 1);
    if (out == NULL) return JS_ThrowOutOfMemory(ctx);
    if (n > 0) {
        invalid = false;
        utf8_decode_lenient(in, n, out, &invalid);
    }
    JSValue text = JS_NewStringLen(ctx, (const char *)out, out_len);
    free(out);
    return text;
}

/* Calls the settle callback for one finished request, then frees the request. */
static void settle_fetch(KuiJs *js, KuiJsFetch *node) {
    JSContext *ctx = js->context;
    KuiNetResult result;
    kui_net_take(node->request, &result);
    JSValue argv[8];
    argv[0] = JS_NewBool(ctx, result.transport_ok);
    argv[1] = JS_NewInt32(ctx, result.status);
    argv[2] = JS_NewString(ctx, result.status_text);
    argv[3] = latin1_string(ctx, result.headers != NULL ? result.headers : "", result.headers_length);
    argv[4] = result.body != NULL ? JS_NewArrayBufferCopy(ctx, result.body, result.body_length)
                                  : JS_UNDEFINED;
    argv[5] = JS_NewString(ctx, result.url);
    argv[6] = JS_NewBool(ctx, result.redirects > 0);
    argv[7] = JS_NewString(ctx, result.error);
    js->steps = 0;
    js->aborted = false;
    js->script_depth++;
    JSValue call = JS_Call(ctx, node->settle, JS_UNDEFINED, 8, argv);
    js->script_depth--;
    if (JS_IsException(call)) {
        JSValue exception = JS_GetException(ctx);
        copy_error(js, exception);
        JS_FreeValue(ctx, exception);
    }
    JS_FreeValue(ctx, call);
    for (int i = 0; i < 8; i++) JS_FreeValue(ctx, argv[i]);
    JS_FreeValue(ctx, node->settle);
    kui_net_result_free(&result);
    free(node);
    drain_jobs(js);
}

/* Settles the requests that had finished when this pass began, oldest first. A request
 * that finishes while a callback runs waits for the next tick, so one callback cannot
 * keep the frame busy. A callback that cancels a due request removes it from the list,
 * so the pass never settles it. */
static void deliver_fetches(KuiJs *js) {
    for (KuiJsFetch *node = js->fetches; node != NULL; node = node->next) {
        node->due = kui_net_finished(node->request);
    }
    for (;;) {
        /* The list is newest first, so the last due entry is the oldest. */
        KuiJsFetch **oldest = NULL;
        for (KuiJsFetch **link = &js->fetches; *link != NULL; link = &(*link)->next) {
            if ((*link)->due) oldest = link;
        }
        if (oldest == NULL) break;
        KuiJsFetch *node = *oldest;
        *oldest = node->next;
        settle_fetch(js, node);
    }
}

void kui_js_tick(KuiJs *js, double delta_ms) {
    if (js == NULL) return;
    js->now_ms += delta_ms > 0.0 ? delta_ms : 0.0;
    drain_jobs(js);
    deliver_fetches(js);
    run_callbacks(js, JS_TIMEOUT);
    run_callbacks(js, JS_FRAME);
    run_callbacks(js, JS_IDLE);
}

const char *kui_js_error(KuiJs *js) {
    return js != NULL ? js->error : "";
}

static void call_listener(JSContext *ctx, KuiJs *js, JSValue callback, KuiDomNode *node,
                          JSValue event, int phase, bool passive, int target_kind) {
    JS_SetPropertyStr(ctx, event, "eventPhase", JS_NewInt32(ctx, phase));
    JS_SetPropertyStr(ctx, event, "__passive", JS_NewBool(ctx, passive));
    JSValue this_value;
    if (target_kind == 1) {
        JSValue global = JS_GetGlobalObject(ctx);
        this_value = JS_GetPropertyStr(ctx, global, "document");
        JS_FreeValue(ctx, global);
    } else if (target_kind == 2) {
        this_value = JS_GetGlobalObject(ctx);
    } else {
        this_value = wrap_element(js, node);
    }
    JS_SetPropertyStr(ctx, event, "currentTarget", JS_DupValue(ctx, this_value));
    bool object = !JS_IsFunction(ctx, callback);
    JSValue function = object ? JS_GetPropertyStr(ctx, callback, "handleEvent") : callback;
    JSValue result = JS_IsFunction(ctx, function)
        ? JS_Call(ctx, function, object ? callback : this_value, 1, &event)
        : function;
    if (object && JS_IsFunction(ctx, function)) JS_FreeValue(ctx, function);
    JS_FreeValue(ctx, this_value);
    if (JS_IsException(result)) {
        JSValue exception = JS_GetException(ctx);
        copy_error(js, exception);
        JS_FreeValue(ctx, exception);
    }
    JS_FreeValue(ctx, result);
}

static bool event_flag(JSContext *ctx, JSValue event, const char *name) {
    JSValue value = JS_GetPropertyStr(ctx, event, name);
    bool set = JS_ToBool(ctx, value) > 0;
    JS_FreeValue(ctx, value);
    return set;
}

static bool dispatch_phase(KuiJs *js, KuiDomNode *node, const char *type, JSValue event,
                           int target_kind, bool capture, int phase, bool *called) {
    JSContext *ctx = js->context;
    if (js->aborted || event_flag(ctx, event, "__stopped")) return false;
    /* Each invocation sees the registrations present at its start. A nested
     * dispatch can remove or add listeners and compact the same array. */
    uint64_t limit = js->next_listener_id, last = 0;
    for (int i = 0; i < js->listener_count;) {
        KuiJsListener listener = js->listeners[i];
        if (listener.id > limit) break;
        if (listener.id <= last || listener.node != node || listener.target_kind != target_kind ||
            listener.capture != capture || strcmp(listener.event, type) != 0) {
            i++;
            continue;
        }
        last = listener.id;
        JSValue callback = JS_DupValue(ctx, listener.function);
        if (listener.once) remove_listener_at(js, i);
        *called = true;
        call_listener(ctx, js, callback, node, event, phase, listener.passive, target_kind);
        JS_FreeValue(ctx, callback);
        if (js->aborted || event_flag(ctx, event, "__immediate")) return false;
        i = i < js->listener_count && js->listeners[i].id == last ? i + 1 : 0;
    }
    return !event_flag(ctx, event, "__stopped");
}

void kui_js_set_event_pointer(KuiJs *js, double x, double y, int button, int mods) {
    if (js == NULL) return;
    js->event_x = x;
    js->event_y = y;
    js->event_button = button;
    js->event_mods = mods;
}

void kui_js_set_event_key(KuiJs *js, const char *key, int code, bool repeat, int mods) {
    if (js == NULL) return;
    snprintf(js->event_key, sizeof(js->event_key), "%s", key != NULL ? key : "");
    js->event_keycode = code;
    js->event_repeat = repeat;
    js->event_mods = mods;
}

bool kui_js_last_default_prevented(KuiJs *js) {
    return js != NULL && js->last_prevented;
}

/* Walks the phases of one event over the path of its target. An element target runs
 * through its ancestors, the document and the window. The document target runs the window
 * capture phase, the document, then the window when the event bubbles. The window target
 * runs only its own listeners. */
static void run_event_phases(KuiJs *js, KuiDomNode *node, int target_kind, const char *type,
                             JSValue event, bool bubbles, bool *called) {
    if (target_kind == KUI_JS_TARGET_WINDOW) {
        if (dispatch_phase(js, js->root, type, event, 2, true, 2, called))
            dispatch_phase(js, js->root, type, event, 2, false, 2, called);
        return;
    }
    if (target_kind == KUI_JS_TARGET_DOCUMENT) {
        bool proceed = dispatch_phase(js, js->root, type, event, 2, true, 1, called) &&
                       dispatch_phase(js, js->root, type, event, 1, true, 2, called) &&
                       dispatch_phase(js, js->root, type, event, 1, false, 2, called);
        if (proceed && bubbles) dispatch_phase(js, js->root, type, event, 2, false, 3, called);
        return;
    }
    KuiDomNode *stack_path[32];
    int depth = 0;
    for (KuiDomNode *it = node; it != NULL; it = kui_dom_parent(it)) depth++;
    KuiDomNode **path = depth <= 32 ? stack_path : malloc((size_t)depth * sizeof(*path));
    if (path == NULL) return;
    KuiDomNode *current = node;
    for (int i = 0; i < depth; i++, current = kui_dom_parent(current)) path[i] = current;
    bool connected = path[depth - 1] == js->root;
    bool proceed = true;
    if (connected) {
        proceed = dispatch_phase(js, js->root, type, event, 2, true, 1, called) &&
                  dispatch_phase(js, js->root, type, event, 1, true, 1, called);
    }
    for (int i = depth - 1; i > 0 && proceed; i--)
        proceed = dispatch_phase(js, path[i], type, event, 0, true, 1, called);
    if (proceed) {
        proceed = dispatch_phase(js, node, type, event, 0, true, 2, called) &&
                  dispatch_phase(js, node, type, event, 0, false, 2, called);
    }
    if (bubbles) {
        for (int i = 1; i < depth && proceed; i++)
            proceed = dispatch_phase(js, path[i], type, event, 0, false, 3, called);
        if (proceed && connected && dispatch_phase(js, js->root, type, event, 1, false, 3, called))
            dispatch_phase(js, js->root, type, event, 2, false, 3, called);
    }
    if (path != stack_path) free(path);
}

/* Clears the state a dispatch sets on its event and records whether the page prevented the
 * default action. The canceled flag stays on the event, as the DOM specification keeps it. */
static void finish_dispatch(KuiJs *js, JSValue event) {
    JSContext *ctx = js->context;
    JS_SetPropertyStr(ctx, event, "currentTarget", JS_NULL);
    JS_SetPropertyStr(ctx, event, "eventPhase", JS_NewInt32(ctx, 0));
    JS_SetPropertyStr(ctx, event, "__passive", JS_FALSE);
    JS_SetPropertyStr(ctx, event, "__stopped", JS_FALSE);
    JS_SetPropertyStr(ctx, event, "__immediate", JS_FALSE);
    JS_SetPropertyStr(ctx, event, "__dispatching", JS_FALSE);
    js->last_prevented = event_flag(ctx, event, "__prevented");
}

/* Types a page can cancel. A preventDefault on any other type has no effect. */
static bool native_cancelable(const char *type) {
    static const char *const types[] = {
        "click", "contextmenu", "dragstart", "keydown", "keypress", "keyup", "mousedown",
        "mouseup", "pointerdown", "submit", "touchmove", "touchstart", "wheel",
    };
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
        if (strcmp(type, types[i]) == 0) return true;
    }
    return false;
}

/* The Event the engine hands to listeners for a native input. Its prototype is Event.prototype,
 * so the page's instanceof checks and preventDefault and stopPropagation work as on the web. */
static JSValue new_native_event(KuiJs *js, KuiDomNode *node, const char *type, bool bubbles) {
    JSContext *ctx = js->context;
    JSValue event = JS_NewObjectProto(ctx, js->event_proto);
    JS_SetPropertyStr(ctx, event, "type", JS_NewString(ctx, type));
    JS_SetPropertyStr(ctx, event, "target", wrap_element(js, node));
    JS_SetPropertyStr(ctx, event, "currentTarget", JS_NULL);
    JS_SetPropertyStr(ctx, event, "eventPhase", JS_NewInt32(ctx, 0));
    JS_SetPropertyStr(ctx, event, "bubbles", JS_NewBool(ctx, bubbles));
    JS_SetPropertyStr(ctx, event, "cancelable", JS_NewBool(ctx, native_cancelable(type)));
    JS_SetPropertyStr(ctx, event, "composed", JS_FALSE);
    JS_SetPropertyStr(ctx, event, "defaultPrevented", JS_FALSE);
    JS_SetPropertyStr(ctx, event, "isTrusted", JS_TRUE);
    JS_SetPropertyStr(ctx, event, "timeStamp", JS_NewFloat64(ctx, js->now_ms));
    JS_SetPropertyStr(ctx, event, "clientX", JS_NewFloat64(ctx, js->event_x));
    JS_SetPropertyStr(ctx, event, "clientY", JS_NewFloat64(ctx, js->event_y));
    JS_SetPropertyStr(ctx, event, "pageX", JS_NewFloat64(ctx, js->event_x));
    JS_SetPropertyStr(ctx, event, "pageY", JS_NewFloat64(ctx, js->event_y));
    JS_SetPropertyStr(ctx, event, "button", JS_NewInt32(ctx, js->event_button));
    JS_SetPropertyStr(ctx, event, "buttons", JS_NewInt32(ctx, js->event_button == 0 ? 1 : 2));
    JS_SetPropertyStr(ctx, event, "shiftKey", JS_NewBool(ctx, (js->event_mods & 1) != 0));
    JS_SetPropertyStr(ctx, event, "ctrlKey", JS_NewBool(ctx, (js->event_mods & 2) != 0));
    JS_SetPropertyStr(ctx, event, "altKey", JS_NewBool(ctx, (js->event_mods & 4) != 0));
    JS_SetPropertyStr(ctx, event, "metaKey", JS_NewBool(ctx, (js->event_mods & 8) != 0));
    JS_SetPropertyStr(ctx, event, "key", JS_NewString(ctx, js->event_key));
    JS_SetPropertyStr(ctx, event, "code", JS_NewString(ctx, js->event_key));
    JS_SetPropertyStr(ctx, event, "keyCode", JS_NewInt32(ctx, js->event_keycode));
    JS_SetPropertyStr(ctx, event, "which", JS_NewInt32(ctx, js->event_keycode));
    JS_SetPropertyStr(ctx, event, "repeat", JS_NewBool(ctx, js->event_repeat));
    JS_SetPropertyStr(ctx, event, "__stopped", JS_FALSE);
    JS_SetPropertyStr(ctx, event, "__immediate", JS_FALSE);
    JS_SetPropertyStr(ctx, event, "__prevented", JS_FALSE);
    JS_SetPropertyStr(ctx, event, "__passive", JS_FALSE);
    return event;
}

/* Throws a DOMException with the given message and name, as the DOM specification requires. */
static JSValue throw_dom_exception(JSContext *ctx, const char *message, const char *name) {
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue constructor = JS_GetPropertyStr(ctx, global, "DOMException");
    JS_FreeValue(ctx, global);
    JSValue args[2] = {JS_NewString(ctx, message), JS_NewString(ctx, name)};
    JSValue error = JS_CallConstructor(ctx, constructor, 2, args);
    JS_FreeValue(ctx, constructor);
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    if (JS_IsException(error)) return error;
    return JS_Throw(ctx, error);
}

/* dispatchEvent for an element, the document or the window. The page's Event runs through the
 * same phases as a native event. The call returns !defaultPrevented. */
static JSValue dispatch_from_script(KuiJs *js, KuiDomNode *node, int target_kind, int argc, JSValueConst *argv) {
    JSContext *ctx = js->context;
    if (argc < 1) return JS_ThrowTypeError(ctx, "dispatchEvent needs an Event argument");
    JSValueConst event = argv[0];
    int is_event = JS_IsInstanceOf(ctx, event, js->event_ctor);
    if (is_event < 0) return JS_EXCEPTION;
    if (is_event == 0) return JS_ThrowTypeError(ctx, "dispatchEvent parameter 1 is not of type Event");
    if (event_flag(ctx, event, "__dispatching"))
        return throw_dom_exception(ctx, "The event is already being dispatched", "InvalidStateError");
    JSValue type_value = JS_GetPropertyStr(ctx, event, "type");
    const char *type = JS_ToCString(ctx, type_value);
    JS_FreeValue(ctx, type_value);
    if (type == NULL) return JS_EXCEPTION;
    JSValue target;
    if (target_kind == KUI_JS_TARGET_ELEMENT) {
        target = wrap_element(js, node);
    } else {
        JSValue global = JS_GetGlobalObject(ctx);
        target = target_kind == KUI_JS_TARGET_DOCUMENT ? JS_GetPropertyStr(ctx, global, "document")
                                                       : JS_DupValue(ctx, global);
        JS_FreeValue(ctx, global);
    }
    if (JS_SetPropertyStr(ctx, event, "target", target) < 0) {
        JS_FreeCString(ctx, type);
        return JS_EXCEPTION;
    }
    bool bubbles = event_flag(ctx, event, "bubbles");
    if (js->script_depth == 0) {
        js->steps = 0;
        js->aborted = false;
    }
    js->script_depth++;
    JS_SetPropertyStr(ctx, event, "__dispatching", JS_TRUE);
    bool called = false;
    run_event_phases(js, node, target_kind, type, event, bubbles, &called);
    finish_dispatch(js, event);
    bool prevented = js->last_prevented;
    JS_FreeCString(ctx, type);
    js->script_depth--;
    drain_jobs(js);
    return JS_NewBool(ctx, !prevented);
}

static JSValue js_element_dispatch_event(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    KuiJs *js = JS_GetContextOpaque(ctx);
    KuiDomNode *node = node_arg(ctx, this_val);
    if (node == NULL || kui_dom_node_index(js->dom, node) < 0)
        return JS_ThrowTypeError(ctx, "dispatchEvent is defined only on elements");
    return dispatch_from_script(js, node, KUI_JS_TARGET_ELEMENT, argc, argv);
}

static JSValue js_document_dispatch_event(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    return dispatch_from_script(js, js->root, KUI_JS_TARGET_DOCUMENT, argc, argv);
}

static JSValue js_window_dispatch_event(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    return dispatch_from_script(js, js->root, KUI_JS_TARGET_WINDOW, argc, argv);
}

/* Records an exception that an EventTarget listener threw, as the element listeners do. */
static JSValue js_report_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    KuiJs *js = JS_GetContextOpaque(ctx);
    if (argc > 0) copy_error(js, argv[0]);
    return JS_UNDEFINED;
}

bool kui_js_dispatch(KuiJs *js, KuiDomNode *node, const char *event_type) {
    if (js == NULL || event_type == NULL || kui_dom_node_index(js->dom, node) < 0) return false;
    bool bubbles = strcmp(event_type, "focus") != 0 && strcmp(event_type, "blur") != 0 &&
                   strcmp(event_type, "mouseenter") != 0 && strcmp(event_type, "mouseleave") != 0;
    if (js->script_depth == 0) {
        js->steps = 0;
        js->aborted = false;
    }
    JSContext *ctx = js->context;
    JSValue event = new_native_event(js, node, event_type, bubbles);
    bool called = false;
    js->script_depth++;
    JS_SetPropertyStr(ctx, event, "__dispatching", JS_TRUE);
    run_event_phases(js, node, KUI_JS_TARGET_ELEMENT, event_type, event, bubbles, &called);
    finish_dispatch(js, event);
    JS_FreeValue(ctx, event);
    js->script_depth--;
    drain_jobs(js);
    return called;
}

bool kui_js_eval_simple(KuiJs *js, const char *source) {
    return kui_js_eval(js, source, "<app>", NULL, 0);
}

int kui_js_eval_int(KuiJs *js, const char *source, int fallback) {
    if (!kui_js_eval_simple(js, source)) return fallback;
    char *end = NULL;
    long value = strtol(js->result, &end, 10);
    return end != js->result ? (int)value : fallback;
}

const char *kui_js_console(KuiJs *js) {
    return js != NULL ? js->console : "";
}

const char *kui_js_result(KuiJs *js) {
    return js != NULL ? js->result : "";
}

bool kui_dom_dispatch_click(KuiApp app, KuiDom *dom, KuiJs *js) {
    if (js == NULL || js->dom != dom || !kui_event_activated(app)) return false;
    const char *key = kui_node_key_text(app, kui_event_node(app));
    KuiDomNode *node = kui_dom_find_key(dom, key);
    if (node == NULL) return false;
    kui_js_dispatch(js, node, "click");
    return true;
}

static void apply_click_default(KuiApp app, KuiDom *dom, KuiJs *js, KuiDomNode *node) {
    if (node == NULL) return;
    const char *tag = kui_dom_tag(node);
    if (strcmp(tag, "input") == 0) {
        const char *type = kui_dom_attribute(node, "type");
        if (strcmp(type, "checkbox") == 0 || strcmp(type, "radio") == 0) {
            if (kui_dom_attribute(node, "checked")[0] == '\0') {
                kui_dom_set_attribute(dom, node, "checked", "checked");
            } else {
                kui_dom_remove_attribute(dom, node, "checked");
            }
            kui_js_dispatch(js, node, "input");
            kui_js_dispatch(js, node, "change");
        }
    } else if (strcmp(tag, "a") == 0) {
        const char *href = kui_dom_attribute(node, "href");
        if (strncmp(href, "http://", 7) == 0 || strncmp(href, "https://", 8) == 0 ||
            strncmp(href, "mailto:", 7) == 0)
            kui_open_url(app, href);
    }
}

bool kui_dom_dispatch_click_event(KuiApp app, KuiDom *dom, KuiJs *js) {
    if (js == NULL) return false;
    kui_js_set_event_pointer(js, kui_event_x(app), kui_event_y(app),
                             kui_event_primary(app) ? 0 : 1, kui_event_mods(app));
    bool dispatched = kui_dom_dispatch_click(app, dom, js);
    if (dispatched && !js->last_prevented) {
        const char *key = kui_node_key_text(app, kui_event_node(app));
        KuiDomNode *node = key != NULL ? kui_dom_find_key(dom, key) : NULL;
        apply_click_default(app, dom, js, node);
    }
    return dispatched;
}

bool kui_dom_dispatch_key_event(KuiApp app, KuiDom *dom, KuiJs *js, const char *type) {
    if (js == NULL || dom == NULL || type == NULL) return false;
    KuiNode focused = kui_focused(app);
    if (focused == 0) return false;
    const char *name = kui_node_key_text(app, focused);
    KuiDomNode *node = kui_dom_find_key(dom, name);
    if (node == NULL) return false;
    int code = kui_event_key(app);
    char key[32];
    int length = kui_event_text_len(app);
    if (length > 0 && length < (int)sizeof(key)) {
        int count = 0;
        for (int i = 0; i < length && count < (int)sizeof(key) - 1; i++) {
            int byte = kui_event_text_byte(app, i);
            if (byte > 0 && byte < 128) key[count++] = (char)byte;
        }
        key[count] = '\0';
    } else if (code == 13) snprintf(key, sizeof(key), "Enter");
    else if (code == 32) snprintf(key, sizeof(key), " ");
    else if (code == 27) snprintf(key, sizeof(key), "Escape");
    else if (code == 9) snprintf(key, sizeof(key), "Tab");
    else if (code == 8) snprintf(key, sizeof(key), "Backspace");
    else if (code == 46) snprintf(key, sizeof(key), "Delete");
    else snprintf(key, sizeof(key), "%c", code >= 32 && code < 127 ? code : '?');
    kui_js_set_event_key(js, key, code, false, kui_event_mods(app));
    bool dispatched = kui_js_dispatch(js, node, type);
    if (dispatched && strcmp(type, "keydown") == 0 && !js->last_prevented &&
        (code == 13 || code == 32)) {
        const char *tag = kui_dom_tag(node);
        const char *node_type = kui_dom_attribute(node, "type");
        bool activates = strcmp(tag, "button") == 0 || strcmp(tag, "a") == 0 ||
                         (strcmp(tag, "input") == 0 &&
                          (strcmp(node_type, "checkbox") == 0 || strcmp(node_type, "radio") == 0 ||
                           strcmp(node_type, "submit") == 0));
        if (activates) {
            kui_js_dispatch(js, node, "click");
            if (!js->last_prevented) apply_click_default(app, dom, js, node);
        } else if (code == 13) {
            KuiDomNode *form = node;
            while (form != NULL && strcmp(kui_dom_tag(form), "form") != 0)
                form = kui_dom_parent(form);
            if (form != NULL) {
                kui_js_dispatch(js, form, "submit");
                if (!js->last_prevented) {
                    const char *action = kui_dom_attribute(form, "action");
                    if (strncmp(action, "http://", 7) == 0 || strncmp(action, "https://", 8) == 0)
                        kui_open_url(app, action);
                }
            }
        }
    }
    return dispatched;
}


static KuiDomNode *focused_dom_input(KuiDomNode *node) {
    if (node == NULL) return NULL;
    if (!kui_dom_is_text(node) && kui_dom_state(node, "focus")) {
        const char *tag = kui_dom_tag(node);
        if (strcmp(tag, "input") == 0 || strcmp(tag, "textarea") == 0) return node;
    }
    for (KuiDomNode *child = kui_dom_first_child(node); child != NULL;
         child = kui_dom_next_sibling(child)) {
        KuiDomNode *found = focused_dom_input(child);
        if (found != NULL) return found;
    }
    return NULL;
}

bool kui_dom_focused_text_input(KuiApp app, KuiDom *dom, KuiJs *js) {
    if (dom == NULL || js == NULL) return false;
    KuiDomNode *node = focused_dom_input(kui_dom_root(dom));
    const char *key = node != NULL ? kui_dom_attribute(node, "data-kui-key") : NULL;
    if (node == NULL || key == NULL || key[0] == '\0') {
        KuiNode focused = kui_focused(app);
        if (focused == 0) return false;
        key = kui_node_key_text(app, focused);
        node = kui_dom_find_key(dom, key);
    }
    if (node == NULL || key == NULL || kui_dom_is_text(node)) return false;
    kui_dom_append_event_text(dom, node, app);
    kui_node_bind_dom_text(app, key, node);
    kui_js_dispatch(js, node, "input");
    return true;
}

bool kui_dom_focused_backspace(KuiApp app, KuiDom *dom, KuiJs *js) {
    if (dom == NULL || js == NULL) return false;
    KuiDomNode *node = focused_dom_input(kui_dom_root(dom));
    const char *key = node != NULL ? kui_dom_attribute(node, "data-kui-key") : NULL;
    if (node == NULL || key == NULL || key[0] == '\0') {
        KuiNode focused = kui_focused(app);
        if (focused == 0) return false;
        key = kui_node_key_text(app, focused);
        node = kui_dom_find_key(dom, key);
    }
    if (node == NULL || key == NULL || kui_dom_is_text(node)) return false;
    kui_dom_backspace(dom, node);
    kui_node_bind_dom_text(app, key, node);
    kui_js_dispatch(js, node, "input");
    return true;
}


static char *event_text_copy(KuiApp app, char *buffer, size_t capacity) {
    int length = kui_event_text_len(app);
    if (length < 0) length = 0;
    if ((size_t)length >= capacity) length = (int)capacity - 1;
    for (int i = 0; i < length; i++) buffer[i] = (char)kui_event_text_byte(app, i);
    buffer[length] = '\0';
    return buffer;
}

bool kui_dom_focused_preedit(KuiApp app, KuiDom *dom, KuiJs *js) {
    if (dom == NULL || js == NULL) return false;
    KuiDomNode *node = focused_dom_input(kui_dom_root(dom));
    const char *key = node != NULL ? kui_dom_attribute(node, "data-kui-key") : NULL;
    if (node == NULL || key == NULL || key[0] == '\0') {
        KuiNode focused = kui_focused(app);
        if (focused == 0) return false;
        key = kui_node_key_text(app, focused);
        node = kui_dom_find_key(dom, key);
    }
    if (node == NULL || key == NULL || key[0] == '\0') return false;
    KuiNode native = kui_node_find(app, key);
    if (native == 0) return false;
    char text[256];
    event_text_copy(app, text, sizeof(text));
    kui_node_preedit(app, native, text, kui_event_preedit_caret(app));
    kui_js_dispatch(js, node, "compositionupdate");
    return true;
}

bool kui_dom_focused_commit(KuiApp app, KuiDom *dom, KuiJs *js) {
    if (dom == NULL || js == NULL) return false;
    KuiDomNode *node = focused_dom_input(kui_dom_root(dom));
    const char *key = node != NULL ? kui_dom_attribute(node, "data-kui-key") : NULL;
    if (node == NULL || key == NULL || key[0] == '\0') {
        KuiNode focused = kui_focused(app);
        if (focused == 0) return false;
        key = kui_node_key_text(app, focused);
        node = kui_dom_find_key(dom, key);
    }
    if (node == NULL || key == NULL || key[0] == '\0') return false;
    KuiNode native = kui_node_find(app, key);
    if (native == 0) return false;
    kui_dom_append_event_text(dom, node, app);
    kui_node_preedit(app, native, "", 0);
    kui_node_bind_dom_text(app, key, node);
    kui_js_dispatch(js, node, "compositionend");
    kui_js_dispatch(js, node, "input");
    return true;
}
