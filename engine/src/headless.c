#include "internal.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#define mkdir(path, mode) _mkdir(path)
#define read(fd, buffer, size) _read(fd, buffer, (unsigned)(size))
#define write(fd, buffer, size) _write(fd, buffer, (unsigned)(size))
#else
#include <unistd.h>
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
    if (app->headless) {
        if (!kui_gpu_readback(app, &surface)) return 0;
    } else if (!app->software) {
        if (!kui_gpu_picture(app, &surface)) return 0;
    } else {
        /* The software renderer keeps the pixels that it gave to the window. */
        int width = 0, height = 0;
        SDL_GetWindowSizeInPixels(app->window, &width, &height);
        if (app->soft_pixels == NULL || app->soft_pixels_size != (size_t)width * (size_t)height * 4) return 0;
        surface = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, app->soft_pixels, width * 4);
    }
    if (surface == NULL) return 0;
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
    if (node->value_text[0] != '\0' && !node->secure) {
        fprintf(out, ",\"value\":");
        json_string(out, node->value_text);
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
        json_string(out, node->secure ? "Secure field" :
                    node->label[0] == '\0' && node->kind == KUI_TEXT ? node->text : node->label);
        fprintf(out, ",\"value\":");
        json_string(out, node->secure ? "" : node->value_text[0] != '\0' ? node->value_text : node->text);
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
    for (int link = node->first_link; link > 0; link = app->nodes[link].next_sibling) write_a11y(out, app, link, first);
    for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
        if (app->nodes[child].used) {
            write_a11y(out, app, child, first);
        }
    }
}

static void write_tree(FILE *out, KuiAppRec *app) {
    fprintf(out, "{\"frame\":%llu,\"size\":[%d,%d],\"elements\":[", app->frame,
            app->width, app->height);
    if (app->root >= 0) kui_tree_write_node(out, app, app->root, 0);
    fprintf(out, "],\"accessibility\":[");
    bool first = true;
    kui_links_place(app);
    if (app->root >= 0) write_a11y(out, app, app->root, &first);
    fprintf(out, "]");
    if (app->last_popup[0] != '\0') {
        fprintf(out, ",\"popup\":");
        json_string(out, app->last_popup);
    }
    fprintf(out, "}\n");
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
    write_tree(out, app);
    fclose(out);
    return 1;
}

/* The live run an editor shows as a preview. The app runs as it would in a window, without one:
 * a thread reads input lines from standard input in the KUI_SCRIPT format, and every drawn frame
 * goes to a file descriptor of its own, so the app's prints stay on standard output.
 *
 * Each message is one JSON line. A "frame" line is followed by the RGBA bytes of the rectangles it
 * names, top to bottom, which are the parts that changed. The reader answers each frame with
 * {"type":"ack"}. With two frames unanswered the app waits, so a slow reader lowers the frame
 * rate and never falls behind. {"type":"tree"} asks for the node tree of the next frame. The lines
 * between {"type":"replay"} and {"type":"replay_end"} run without pauses and send no frames, so a
 * rebuilt app reaches the state of the one it replaces. A {"type":"replayed"} line follows, and then
 * a whole frame. */
typedef struct KuiLive {
    int fd;
    SDL_Mutex *lock;
    SDL_Condition *changed;
    char *input; /* complete lines the app has not read yet */
    size_t input_used;
    size_t input_capacity;
    int unanswered;
    bool closed;
    bool woken;
    bool tree_wanted;
    bool watching;
    bool replaying;
    bool replay_read; /* the last line of the replay has arrived */
    unsigned char *shown; /* the pixels the reader has */
    int shown_width;
    int shown_height;
    char cursor[32];
} KuiLive;

static bool live_write(KuiLive *live, const void *data, size_t size) {
    const char *from = data;
    while (size > 0) {
        long count = (long)write(live->fd, from, size < (1u << 20) ? size : (1u << 20));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        from += count;
        size -= (size_t)count;
    }
    return true;
}

static bool live_append(KuiLive *live, const char *line, size_t length) {
    if (live->input_used + length + 1 > live->input_capacity) {
        size_t capacity = live->input_capacity > 0 ? live->input_capacity : 4096;
        while (capacity < live->input_used + length + 1) capacity *= 2;
        char *grown = realloc(live->input, capacity);
        if (grown == NULL) return false;
        live->input = grown;
        live->input_capacity = capacity;
    }
    memcpy(live->input + live->input_used, line, length);
    live->input_used += length;
    live->input[live->input_used++] = '\0';
    return true;
}

static int SDLCALL live_reader(void *data) {
    KuiLive *live = data;
    char *line = NULL;
    size_t used = 0, capacity = 0;
    char chunk[4096];
    for (;;) {
        int count = (int)read(0, chunk, sizeof(chunk));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        SDL_LockMutex(live->lock);
        for (int i = 0; i < count; i++) {
            if (chunk[i] != '\n') {
                if (used + 1 > capacity) {
                    size_t grown_capacity = capacity > 0 ? capacity * 2 : 256;
                    char *grown = realloc(line, grown_capacity);
                    if (grown == NULL) continue;
                    line = grown;
                    capacity = grown_capacity;
                }
                line[used++] = chunk[i];
                continue;
            }
            /* Answered here, because the app may be waiting for the answer. */
            if (used == 14 && memcmp(line, "{\"type\":\"ack\"}", 14) == 0) {
                if (live->unanswered > 0) live->unanswered--;
            } else if (used > 0) {
                live_append(live, line, used);
            }
            used = 0;
        }
        SDL_BroadcastCondition(live->changed);
        SDL_UnlockMutex(live->lock);
    }
    free(line);
    SDL_LockMutex(live->lock);
    live->closed = true;
    SDL_BroadcastCondition(live->changed);
    SDL_UnlockMutex(live->lock);
    return 0;
}

bool kui_live_open(KuiAppRec *app, int fd) {
    KuiLive *live = calloc(1, sizeof(*live));
    if (live == NULL) return false;
    live->fd = fd;
    live->lock = SDL_CreateMutex();
    live->changed = SDL_CreateCondition();
#ifdef _WIN32
    _setmode(fd, _O_BINARY);
    _setmode(0, _O_BINARY);
#endif
    SDL_Thread *thread = live->lock != NULL && live->changed != NULL
                             ? SDL_CreateThread(live_reader, "kui-live-input", live) : NULL;
    if (thread == NULL) {
        SDL_DestroyCondition(live->changed);
        SDL_DestroyMutex(live->lock);
        free(live);
        return false;
    }
    SDL_DetachThread(thread);
    app->live = live;
    return true;
}

/* A worker thread wakes the loop with an SDL event, as it does in a window. */
static bool SDLCALL live_watch(void *data, SDL_Event *event) {
    KuiLive *live = data;
    if (event->type == SDL_EVENT_USER) {
        SDL_LockMutex(live->lock);
        live->woken = true;
        SDL_BroadcastCondition(live->changed);
        SDL_UnlockMutex(live->lock);
    }
    return true;
}

/* Whether the run follows the real clock. A test steps its clock itself, and a replay skips ahead. */
bool kui_live_paced(const KuiAppRec *app) {
    return app->live != NULL && !app->live->replaying;
}

void kui_live_close(KuiAppRec *app) {
    if (app->live == NULL) return;
    if (app->live->watching) SDL_RemoveEventWatch(live_watch, app->live);
    /* The reader can be blocked on standard input until the process ends, so its state stays. */
    SDL_LockMutex(app->live->lock);
    free(app->live->shown);
    app->live->shown = NULL;
    SDL_UnlockMutex(app->live->lock);
    app->live = NULL;
}

void kui_live_wake(KuiAppRec *app) {
    KuiLive *live = app->live;
    SDL_LockMutex(live->lock);
    live->woken = true;
    SDL_BroadcastCondition(live->changed);
    SDL_UnlockMutex(live->lock);
}

/* Moves the lines that arrived into the script queue. Called with the lock held. */
static void live_take_input(KuiAppRec *app, KuiLive *live) {
    if (app->script_pos > 0 && app->script_pos >= app->script_count) {
        memset(app->script, 0, (size_t)app->script_count * sizeof(KuiScriptEvent));
        app->script_pos = app->script_count = 0;
    }
    for (size_t at = 0; at < live->input_used; at += strlen(live->input + at) + 1) {
        char *line = live->input + at;
        if (strcmp(line, "{\"type\":\"tree\"}") == 0) live->tree_wanted = true;
        else if (strcmp(line, "{\"type\":\"replay\"}") == 0) live->replaying = true;
        else if (strcmp(line, "{\"type\":\"replay_end\"}") == 0) live->replay_read = true;
        else kui_script_line(app, line);
    }
    live->input_used = 0;
}

bool kui_live_poll(KuiAppRec *app, double timeout_ms) {
    KuiLive *live = app->live;
    if (!live->watching) live->watching = SDL_AddEventWatch(live_watch, live);
    Uint64 start = SDL_GetTicksNS();
    for (;;) {
        SDL_LockMutex(live->lock);
        live_take_input(app, live);
        bool closed = live->closed;
        bool woken = live->woken;
        live->woken = false;
        SDL_UnlockMutex(live->lock);
        if (closed) {
            app->running = false;
            return false;
        }
        if (woken) SDL_FlushEvent(SDL_EVENT_USER);
        if (kui_platform_script(app)) return true;
        bool waiting = app->frame < app->script_wait_frame;
        bool caught_up = live->replaying && live->replay_read && !waiting && app->script_pos >= app->script_count;
        if (caught_up) {
            live->replaying = live->replay_read = false;
            static const char replayed[] = "{\"type\":\"replayed\"}\n";
            live_write(live, replayed, sizeof(replayed) - 1);
            live->shown_width = 0; /* Nothing drawn during the replay was sent, so the next frame is whole. */
        }
        bool frame_due = waiting || caught_up || live->tree_wanted;
        if (frame_due && app->script_wait_wake_frame != app->frame + 1) {
            /* One empty event draws the frame that a "wait" counts or a "tree" describes. */
            app->script_wait_wake_frame = app->frame + 1;
            app->event_kind = KUI_EVENT_NONE;
            app->event_node = -1;
            app->event_msg = 0;
            app->event_activated = false;
            return true;
        }
        if (frame_due || woken) return false;
        double passed = (double)(SDL_GetTicksNS() - start) / 1e6;
        if (timeout_ms >= 0.0 && passed >= timeout_ms) return false;
        SDL_LockMutex(live->lock);
        if (live->input_used == 0 && !live->closed && !live->woken) {
            if (timeout_ms < 0.0) SDL_WaitCondition(live->changed, live->lock);
            else SDL_WaitConditionTimeout(live->changed, live->lock, (Sint32)fmin(ceil(timeout_ms - passed), 2147483647.0));
        }
        SDL_UnlockMutex(live->lock);
    }
}

static const char *live_cursor_name(KuiAppRec *app) {
    static const char *names[] = {
        "default", "pointer", "text", "crosshair", "move", "ns-resize", "ew-resize", "not-allowed",
        "grabbing", "default", "wait", "progress", "nwse-resize", "nesw-resize", "n-resize",
        "e-resize", "se-resize", "s-resize", "sw-resize", "w-resize", "none", "grab",
    };
    const KuiNodeRec *custom = NULL;
    int requested = app->pointer_present ? kui_requested_cursor(app, &custom) : 0;
    return requested >= 0 && requested < (int)SDL_arraysize(names) ? names[requested] : "default";
}

/* Rows of unchanged pixels that separate two rectangles. Fewer cost less to send than to split. */
#define KUI_LIVE_GAP 24
#define KUI_LIVE_RECTS 32

typedef struct LiveRect { int x, y, w, h; } LiveRect;

/* The rectangles in which `next` differs from what the reader shows. */
static int live_changes(const KuiLive *live, const SDL_Surface *next, LiveRect rects[KUI_LIVE_RECTS]) {
    if (live->shown == NULL || live->shown_width != next->w || live->shown_height != next->h) {
        rects[0] = (LiveRect){0, 0, next->w, next->h};
        return 1;
    }
    int count = 0;
    size_t row = (size_t)next->w * 4;
    for (int y = 0; y < next->h; y++) {
        const uint32_t *now = (const uint32_t *)((const char *)next->pixels + (size_t)y * (size_t)next->pitch);
        const uint32_t *before = (const uint32_t *)(live->shown + (size_t)y * row);
        if (memcmp(now, before, row) == 0) continue;
        int left = 0, right = next->w;
        while (now[left] == before[left]) left++;
        while (now[right - 1] == before[right - 1]) right--;
        LiveRect *last = count > 0 ? &rects[count - 1] : NULL;
        if (last != NULL && (y - (last->y + last->h) < KUI_LIVE_GAP || count == KUI_LIVE_RECTS)) {
            int end = SDL_max(last->x + last->w, right);
            last->x = SDL_min(last->x, left);
            last->w = end - last->x;
            last->h = y + 1 - last->y;
        } else {
            rects[count++] = (LiveRect){left, y, right - left, 1};
        }
    }
    return count;
}

static bool live_send_frame(KuiAppRec *app, KuiLive *live, const SDL_Surface *surface) {
    LiveRect rects[KUI_LIVE_RECTS];
    int count = live_changes(live, surface, rects);
    const char *cursor = live_cursor_name(app);
    if (count == 0 && strcmp(cursor, live->cursor) == 0) return true;
    SDL_strlcpy(live->cursor, cursor, sizeof(live->cursor));
    size_t row = (size_t)surface->w * 4;
    if (live->shown == NULL || live->shown_width != surface->w || live->shown_height != surface->h) {
        unsigned char *grown = realloc(live->shown, row * (size_t)surface->h);
        if (grown == NULL) return false;
        live->shown = grown;
        live->shown_width = surface->w;
        live->shown_height = surface->h;
    }
    size_t bytes = 0;
    for (int i = 0; i < count; i++) bytes += (size_t)rects[i].w * (size_t)rects[i].h * 4;
    char header[256 + KUI_LIVE_RECTS * 48];
    int used = SDL_snprintf(header, sizeof(header),
                            "{\"type\":\"frame\",\"width\":%d,\"height\":%d,\"size\":[%d,%d],\"cursor\":\"%s\",\"bytes\":%llu,\"rects\":[",
                            surface->w, surface->h, app->width, app->height, cursor, (unsigned long long)bytes);
    for (int i = 0; i < count; i++)
        used += SDL_snprintf(header + used, sizeof(header) - (size_t)used, "%s[%d,%d,%d,%d]", i > 0 ? "," : "",
                             rects[i].x, rects[i].y, rects[i].w, rects[i].h);
    used += SDL_snprintf(header + used, sizeof(header) - (size_t)used, "]}\n");
    unsigned char *payload = malloc(bytes + (size_t)used);
    if (payload == NULL) return false;
    memcpy(payload, header, (size_t)used);
    unsigned char *to = payload + used;
    for (int i = 0; i < count; i++) {
        size_t length = (size_t)rects[i].w * 4;
        for (int y = rects[i].y; y < rects[i].y + rects[i].h; y++) {
            const unsigned char *from = (const unsigned char *)surface->pixels + (size_t)y * (size_t)surface->pitch + (size_t)rects[i].x * 4;
            memcpy(to, from, length);
            memcpy(live->shown + (size_t)y * row + (size_t)rects[i].x * 4, from, length);
            to += length;
        }
    }
    SDL_LockMutex(live->lock);
    live->unanswered++;
    SDL_UnlockMutex(live->lock);
    bool sent = live_write(live, payload, bytes + (size_t)used);
    free(payload);
    return sent;
}

static void live_send_tree(KuiAppRec *app, KuiLive *live) {
    /* The size of a tree is known only once it is written, so it goes through a file. */
    FILE *file = tmpfile();
    if (file == NULL) return;
    fputs("{\"type\":\"tree\",\"tree\":", file);
    write_tree(file, app);
    long size = ftell(file);
    char *text = size > 1 ? malloc((size_t)size + 1) : NULL;
    rewind(file);
    if (text != NULL && fread(text, 1, (size_t)size, file) == (size_t)size) {
        text[size - 1] = '}'; /* write_tree ends its line; the line ends here instead. */
        text[size] = '\n';
        live_write(live, text, (size_t)size + 1);
    }
    free(text);
    fclose(file);
}

void kui_live_present(KuiAppRec *app) {
    KuiLive *live = app->live;
    if (live->replaying) return;
    SDL_LockMutex(live->lock);
    /* A reader that stopped answering, such as a hidden panel, must not hold the app for good. */
    Uint64 deadline = SDL_GetTicksNS() + 1000000000ull;
    while (live->unanswered >= 2 && !live->closed && SDL_GetTicksNS() < deadline)
        SDL_WaitConditionTimeout(live->changed, live->lock, 100);
    SDL_UnlockMutex(live->lock);
    SDL_Surface *surface = NULL;
    bool owned = !(app->software && app->soft_target != NULL);
    if (!owned) surface = app->soft_target;
    else if (!kui_gpu_readback(app, &surface)) surface = NULL;
    bool sent = surface == NULL || live_send_frame(app, live, surface);
    if (owned && surface != NULL) SDL_DestroySurface(surface);
    if (sent && live->tree_wanted) {
        live->tree_wanted = false;
        live_send_tree(app, live);
    }
    if (!sent) app->running = false;
}
