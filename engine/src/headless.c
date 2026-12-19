#include "internal.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir(path, mode) _mkdir(path)
#endif

static void kui_tree_write_node(FILE *out, KuiAppRec *app, int index, int depth);

static void ensure_parent(const char *path) {
    char buffer[1024];
    SDL_strlcpy(buffer, path, sizeof(buffer));
    char *slash = strrchr(buffer, '/');
    if (slash == NULL) {
        return;
    }
    *slash = '\0';
    for (char *p = buffer + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(buffer, 0755);
            *p = '/';
        }
    }
    mkdir(buffer, 0755);
}


int kui_write_snapshot(KuiAppRec *app, const char *path) {
    if (app == NULL || path == NULL) {
        return 0;
    }
    if (app->headless && app->software && app->soft_target != NULL) {
        /* A failed resize may leave the previous surface alive for retry. */
        if (app->soft_target->w != (int)(app->width * app->render_scale) ||
            app->soft_target->h != (int)(app->height * app->render_scale)) return 0;
        ensure_parent(path);
        return SDL_SavePNG(app->soft_target, path) ? 1 : 0;
    }
    SDL_Surface *surface = NULL;
    if (!kui_gpu_readback(app, &surface) || surface == NULL) {
        return 0;
    }
    ensure_parent(path);
    bool ok = SDL_SavePNG(surface, path);
    SDL_DestroySurface(surface);
    return ok ? 1 : 0;
}

static void json_string(FILE *out, const char *text) {
    fputc('"', out);
    if (text != NULL) {
        for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; p++) {
            switch (*p) {
            case '"': fputs("\\\"", out); break;
            case '\\': fputs("\\\\", out); break;
            case '\n': fputs("\\n", out); break;
            case '\r': fputs("\\r", out); break;
            case '\t': fputs("\\t", out); break;
            default:
                if (*p < 0x20) fprintf(out, "\\u%04x", (unsigned)*p);
                else fputc((int)*p, out);
                break;
            }
        }
    }
    fputc('"', out);
}

static void write_frame_bounds(FILE *out, const KuiNodeRec *node) {
    /* Golden trees use a compact display format. Geometry comparisons need
     * the round-trip double value before applying subpixel thresholds. */
    if (getenv("KUI_TREE_PRECISE") != NULL)
        fprintf(out, ",\"frame\":[%.17g,%.17g,%.17g,%.17g]", node->x, node->y, node->w, node->h);
    else
        fprintf(out, ",\"frame\":[%.1f,%.1f,%.1f,%.1f]", node->x, node->y, node->w, node->h);
    KuiTransform t = node->transform;
    if (!kui_transform_is_identity(t)) {
        double frame[4] = {node->x, node->y, node->w, node->h};
        kui_transform_rect(t, frame);
        fprintf(out, ",\"visualFrame\":[%.17g,%.17g,%.17g,%.17g]",
                frame[0], frame[1], frame[2], frame[3]);
    }
}

static bool informative_tree_text(const KuiNodeRec *node) {
    if (strcmp(node->role, "text") != 0 || node->secure) return true;
    const char *content = node->label[0] != '\0' ? node->label : node->text;
    const unsigned char *p = (const unsigned char *)content;
    for (; p != NULL && *p != '\0'; p++) {
        if (*p >= 0x80 || isalnum((int)*p)) return true;
    }
    return false;
}

static void write_children(FILE *out, KuiAppRec *app, int index, int depth) {
    KuiNodeRec *node = &app->nodes[index];
    if (node->first_child < 0) return;
    fprintf(out, ",\"children\":[");
    bool first = true;
    for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
        if (!app->nodes[child].used) continue;
        /* A display: none node, or one animating out after it was hidden, is not in the accessibility tree. */
        if (app->nodes[child].hidden || app->nodes[child].inert) continue;
        if (!informative_tree_text(&app->nodes[child])) continue;
        if (!first) fputc(',', out);
        kui_tree_write_node(out, app, child, depth + 1);
        first = false;
    }
    fputc(']', out);
}

static void kui_tree_write_node(FILE *out, KuiAppRec *app, int index, int depth) {
    KuiNodeRec *node = &app->nodes[index];
    (void)depth;
    fprintf(out, "{\"kind\":%d,\"key\":", node->kind);
    json_string(out, node->key);
    if (node->role[0] != '\0') {
        fprintf(out, ",\"role\":");
        json_string(out, node->role);
    }
    const char *label = node->secure ? "Secure field" : node->label;
    if (label[0] != '\0') {
        fprintf(out, ",\"label\":");
        json_string(out, label);
    }
    const char *text = node->secure ? "" : node->text;
    if (text[0] != '\0') {
        fprintf(out, ",\"text\":");
        json_string(out, text);
    }
    if (node->msg != 0) {
        fprintf(out, ",\"msg\":%d", node->msg);
    }
    write_frame_bounds(out, node);
    if (node->style.scroll_x != 0.0 || node->style.scroll_y != 0.0) {
        fprintf(out, ",\"scroll\":[%.1f,%.1f]", node->style.scroll_x, node->style.scroll_y);
    }
    if (node->disabled) {
        fprintf(out, ",\"enabled\":false,\"disabled\":true");
    }
    if (node->kind == KUI_INPUT || node->kind == KUI_BUTTON) {
        fprintf(out, ",\"value\":");
        json_string(out, node->secure ? "" : node->text);
    }
    bool press = !node->disabled && (node->kind == KUI_BUTTON || node->msg != 0);
    bool set_value = !node->disabled && node->kind == KUI_INPUT;
    if (press || set_value) {
        fprintf(out, ",\"actions\":[%s%s%s]", press ? "\"press\"" : "",
                press && set_value ? ", " : "", set_value ? "\"setValue\"" : "");
    }
    int sel_start = 0, sel_end = 0;
    if (kui_text_selection_range(app, node, &sel_start, &sel_end)) {
        fprintf(out, ",\"selection\":[%d,%d]", sel_start, sel_end);
    }
    if (node->caret_visible) {
        fprintf(out, ",\"caret\":%d", node->caret_index);
    }
    if (node->secure) {
        fprintf(out, ",\"secure\":true");
    }
    if (node->preedit[0] != '\0') {
        fprintf(out, ",\"preedit\":");
        json_string(out, node->secure ? "" : node->preedit);
    }
    const char *shown = node->text;
    bool placeholder_text = false;
    if (node->kind == KUI_INPUT && shown[0] == '\0' && node->placeholder &&
        (node->hint[0] != '\0' || node->label[0] != '\0')) {
        shown = node->hint[0] != '\0' ? node->hint : node->label;
        placeholder_text = true;
    }
    if ((node->kind == KUI_BUTTON || node->kind == KUI_INPUT) && shown[0] != '\0') {
        int saved_face = app->text_face;
        if (node->kind == KUI_INPUT) {
            app->text_face = kui_family_face_for(app, node->style.font_family, node->style.italic);
        }
        double tw = 0.0, th = 0.0;
        kui_text_measure(app, shown, (int)node->style.font_size, &tw, &th);
        double pad_left = node->style.padding[0] > 0.0 ? node->style.padding[0] : 10.0;
        double tx = node->kind == KUI_INPUT ? node->x + pad_left : node->x + (node->w - tw) * 0.5;
        double ty = node->kind == KUI_INPUT
                        ? node->y + (placeholder_text ? fmax((node->h - th) * 0.5, 0.0) : 10.0)
                        : node->y + (node->h - th) * 0.5;
        fprintf(out, ",\"text_frame\":[%.1f,%.1f,%.1f,%.1f]", tx, ty, tw, th);
        app->text_face = saved_face;
    }
    if (node->style.opacity != 1.0) {
        fprintf(out, ",\"opacity\":%.3f", node->style.opacity);
    }
    if (app->focused >= 0 && node == &app->nodes[app->focused]) {
        fprintf(out, ",\"focused\":true");
    }
    if (node->selected) {
        fprintf(out, ",\"selected\":true");
    }
    write_children(out, app, index, depth);
    fprintf(out, "}");
}

static bool wants_a11y(KuiNodeRec *node) {
    if (node->role[0] == '\0' || strcmp(node->role, "group") == 0) return false;
    if (strcmp(node->role, "text") == 0 && !node->secure &&
        !informative_tree_text(node)) return false;
    return true;
}

static void write_a11y(FILE *out, KuiAppRec *app, int index, bool *first) {
    KuiNodeRec *node = &app->nodes[index];
    if (wants_a11y(node) && kui_focus_within_scope(app, index)) {
        if (!*first) {
            fputc(',', out);
        }
        fprintf(out, "{\"handle\":%lld,\"role\":",
                (long long)(((KuiNode)1 << 32) | (KuiNode)(index + 1)));
        json_string(out, node->role);
        fprintf(out, ",\"label\":");
        json_string(out, node->secure ? "Secure field" : node->label);
        fprintf(out, ",\"value\":");
        json_string(out, node->secure ? "" : node->text);
        write_frame_bounds(out, node);
    if (app->focused >= 0 && node == &app->nodes[app->focused]) {
        fprintf(out, ",\"focused\":true");
    }
    if (node->style.scroll_x != 0.0 || node->style.scroll_y != 0.0) {
        fprintf(out, ",\"scroll\":[%.1f,%.1f]", node->style.scroll_x, node->style.scroll_y);
    }
        if (node->style.opacity != 1.0) {
        fprintf(out, ",\"opacity\":%.3f", node->style.opacity);
    }
    if (node->disabled) {
            fprintf(out, ",\"disabled\":true");
        }
        if (node->msg != 0) {
            fprintf(out, ",\"actions\":[\"press\"]");
        }
        fprintf(out, "}");
        *first = false;
    }
    for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
        if (app->nodes[child].used) {
            write_a11y(out, app, child, first);
        }
    }
}

int kui_write_tree(KuiAppRec *app, const char *path) {
    if (getenv("KUI_FOCUS_TRACE") != NULL)
        fprintf(stderr, "tree focused=%d\n", app->focused);
    if (app == NULL || path == NULL) {
        return 0;
    }
    ensure_parent(path);
    FILE *out = fopen(path, "wb");
    if (out == NULL) {
        return 0;
    }
    fprintf(out, "{\"frame\":%llu,\"size\":[%d,%d],\"elements\":[", app->frame,
            app->width, app->height);
    if (app->root >= 0) kui_tree_write_node(out, app, app->root, 0);
    fprintf(out, "],\"accessibility\":[");
    bool first = true;
    if (app->root >= 0) write_a11y(out, app, app->root, &first);
    fprintf(out, "]");
    if (app->last_popup[0] != '\0') {
        fprintf(out, ",\"popup\":");
        json_string(out, app->last_popup);
    }
    fprintf(out, "}\n");
    fclose(out);
    return 1;
}
