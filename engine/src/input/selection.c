/* Selecting text that the user cannot edit, as CSS `user-select: text` allows in a browser.
 *
 * A node marked selectable (and every text node inside it) takes a selection from a drag,
 * a double click (a word) or a triple click (a paragraph). The engine owns the selection,
 * so an app only marks what may be selected. Primary+C copies it. The selection lives in
 * one text node and survives rebuilds by key, or by position and text when it has no key. */
#include "../internal.h"

#include <SDL3/SDL.h>
#include <string.h>

static uint64_t text_hash(const char *text) {
    uint64_t hash = 1469598103934665603ull;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        hash ^= *p;
        hash *= 1099511628211ull;
    }
    return hash;
}

bool kui_text_selectable(const KuiAppRec *app, int index) {
    if (index < 0 || index >= app->node_count) return false;
    const KuiNodeRec *node = &app->nodes[index];
    if (node->kind != KUI_TEXT || node->secure || node->text[0] == '\0') return false;
    for (int i = index; i >= 0; i = app->nodes[i].parent) {
        if (app->nodes[i].selectable) return true;
    }
    return false;
}

/* Word characters: letters, digits, marks and anything outside ASCII, so accented and
 * non-Latin words stay whole. Apostrophes inside a word join it, as in "don't". */
static bool word_byte(const char *text, int at, int length) {
    unsigned char c = (unsigned char)text[at];
    if (c >= 0x80) return true;
    if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_')
        return true;
    if (c == '\'' && at > 0 && at + 1 < length) {
        unsigned char before = (unsigned char)text[at - 1], after = (unsigned char)text[at + 1];
        return (before >= 0x80 || SDL_isalnum(before)) && (after >= 0x80 || SDL_isalnum(after));
    }
    return false;
}

static int utf8_start(const char *text, int at) {
    while (at > 0 && ((unsigned char)text[at] & 0xC0) == 0x80) at--;
    return at;
}

/* The word (or run of spaces, or single punctuation mark) around a byte offset. */
void kui_text_word_at(const char *text, int at, int *start, int *end) {
    int length = (int)strlen(text);
    if (at >= length) at = length > 0 ? length - 1 : 0;
    at = utf8_start(text, at < 0 ? 0 : at);
    if (length == 0) { *start = *end = 0; return; }
    unsigned char c = (unsigned char)text[at];
    int from = at, to = at;
    if (word_byte(text, at, length)) {
        while (from > 0 && word_byte(text, from - 1, length)) from--;
        while (to < length && word_byte(text, to, length)) to++;
    } else if (c == ' ' || c == '\t') {
        while (from > 0 && (text[from - 1] == ' ' || text[from - 1] == '\t')) from--;
        while (to < length && (text[to] == ' ' || text[to] == '\t')) to++;
    } else {
        to = at + 1;
        while (to < length && ((unsigned char)text[to] & 0xC0) == 0x80) to++;
    }
    *start = utf8_start(text, from);
    *end = to;
}

static void paragraph_at(const char *text, int at, int *start, int *end) {
    int length = (int)strlen(text);
    int from = at < length ? at : length, to = from;
    while (from > 0 && text[from - 1] != '\n') from--;
    while (to < length && text[to] != '\n') to++;
    *start = from;
    *end = to;
}

static int node_index_at(KuiAppRec *app, int index, double x, double y) {
    KuiNodeRec *node = &app->nodes[index];
    if (!kui_transform_inverse(node->transform, &x, &y)) return 0;
    return kui_text_node_index(app, node, x, y);
}

static void remember(KuiAppRec *app, int index) {
    const KuiNodeRec *node = &app->nodes[index];
    SDL_strlcpy(app->text_sel_key, node->key, sizeof(app->text_sel_key));
    app->text_sel_node = index;
    app->text_sel_hash = text_hash(node->text);
}

void kui_text_selection_clear(KuiAppRec *app) {
    app->text_sel_node = -1;
    app->text_sel_key[0] = '\0';
    app->text_sel_anchor = app->text_sel_caret = 0;
    app->text_sel_dragging = false;
}

/* Extends the selection to the unit (character, word or paragraph) under `at`. */
static void extend_to(KuiAppRec *app, int at) {
    const char *text = app->nodes[app->text_sel_node].text;
    int start = at, end = at;
    if (app->text_sel_unit == 1) kui_text_word_at(text, at, &start, &end);
    else if (app->text_sel_unit == 2) paragraph_at(text, at, &start, &end);
    if (app->text_sel_unit == 0) {
        app->text_sel_caret = at;
        return;
    }
    /* A word or paragraph drag keeps the unit it started in and grows outward from it. */
    if (start < app->text_sel_unit_start) {
        app->text_sel_anchor = app->text_sel_unit_end;
        app->text_sel_caret = start;
    } else {
        app->text_sel_anchor = app->text_sel_unit_start;
        app->text_sel_caret = end > app->text_sel_unit_end ? end : app->text_sel_unit_end;
    }
}

bool kui_text_selection_pointer_down(KuiAppRec *app, double x, double y, int clicks, int mods) {
    int index = kui_hover_test(app, x, y);
    if (!kui_text_selectable(app, index)) {
        kui_text_selection_clear(app);
        return false;
    }
    int at = node_index_at(app, index, x, y);
    bool extend = (mods & SDL_KMOD_SHIFT) && app->text_sel_node == index;
    remember(app, index);
    app->text_sel_unit = clicks >= 3 ? 2 : clicks == 2 ? 1 : 0;
    if (extend && app->text_sel_unit == 0) {
        app->text_sel_caret = at;
    } else {
        int start = at, end = at;
        if (app->text_sel_unit == 1) kui_text_word_at(app->nodes[index].text, at, &start, &end);
        else if (app->text_sel_unit == 2) paragraph_at(app->nodes[index].text, at, &start, &end);
        app->text_sel_unit_start = start;
        app->text_sel_unit_end = end;
        app->text_sel_anchor = start;
        app->text_sel_caret = end;
    }
    app->text_sel_dragging = true;
    return true;
}

bool kui_text_selection_pointer_move(KuiAppRec *app, double x, double y) {
    if (!app->text_sel_dragging || app->text_sel_node < 0 || app->text_sel_node >= app->node_count)
        return false;
    extend_to(app, node_index_at(app, app->text_sel_node, x, y));
    return true;
}

void kui_text_selection_pointer_up(KuiAppRec *app, double x, double y) {
    if (kui_text_selection_pointer_move(app, x, y)) app->text_sel_dragging = false;
}

/* After a rebuild, finds the node the selection belongs to again, or drops it. */
void kui_text_selection_resolve(KuiAppRec *app) {
    if (app->text_sel_node < 0) return;
    int found = -1;
    if (app->text_sel_key[0] != '\0') {
        for (int i = 0; i < app->node_count; i++) {
            if (app->nodes[i].kind == KUI_TEXT && strcmp(app->nodes[i].key, app->text_sel_key) == 0) {
                found = i;
                break;
            }
        }
    } else if (app->text_sel_node < app->node_count &&
               app->nodes[app->text_sel_node].kind == KUI_TEXT) {
        found = app->text_sel_node;
    }
    if (found < 0 || text_hash(app->nodes[found].text) != app->text_sel_hash) {
        kui_text_selection_clear(app);
        return;
    }
    app->text_sel_node = found;
}

/* The range to draw in a text node: its own (an input's) or the engine's selection. */
bool kui_text_selection_range(const KuiAppRec *app, const KuiNodeRec *node, int *start, int *end) {
    if (node->selection_start != node->selection_end) {
        *start = node->selection_start;
        *end = node->selection_end;
        return true;
    }
    if (app->text_sel_node >= 0 && app->text_sel_node < app->node_count &&
        &app->nodes[app->text_sel_node] == node && app->text_sel_anchor != app->text_sel_caret) {
        *start = app->text_sel_anchor;
        *end = app->text_sel_caret;
        return true;
    }
    return false;
}

/* Primary+C copies the selection when no field holds the keyboard. */
bool kui_text_selection_key(KuiAppRec *app, int key, bool primary) {
    if (!primary || key != SDLK_C || app->text_sel_node < 0 ||
        app->text_sel_anchor == app->text_sel_caret) return false;
    if (app->focused >= 0 && app->focused < app->node_count &&
        app->nodes[app->focused].kind == KUI_INPUT) return false;
    const char *text = app->nodes[app->text_sel_node].text;
    int length = (int)strlen(text);
    int from = app->text_sel_anchor < app->text_sel_caret ? app->text_sel_anchor : app->text_sel_caret;
    int to = app->text_sel_anchor > app->text_sel_caret ? app->text_sel_anchor : app->text_sel_caret;
    if (from < 0) from = 0;
    if (to > length) to = length;
    char copy[KUI_TEXT_CAP];
    int bytes = to - from;
    if (bytes <= 0) return false;
    if (bytes >= (int)sizeof(copy)) bytes = (int)sizeof(copy) - 1;
    memcpy(copy, text + from, (size_t)bytes);
    copy[bytes] = '\0';
    SDL_strlcpy(app->text_sel_copied, copy, sizeof(app->text_sel_copied));
    if (!app->headless) SDL_SetClipboardText(copy);
    return true;
}
