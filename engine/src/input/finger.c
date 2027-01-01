/* Scrolling with a finger. A list follows the finger once it has moved further than a tap wobbles, and glides on
 * when it leaves. The first few points decide who gets the drag: a control that asked for it, or the innermost
 * list that can move that way. That stays so until the finger leaves. */
#include "../internal.h"

#include <math.h>
#include <string.h>

/* A tap wobbles less than this, in points. */
#if defined(SDL_PLATFORM_IOS)
#define KUI_FINGER_SLOP 10.0
#else
#define KUI_FINGER_SLOP 8.0
#endif
/* The speed at the end of a drag counts the last movements only. A finger that rested before it left throws nothing. */
#define KUI_FINGER_RECENT_MS 100.0
#define KUI_FINGER_REST_MS 60.0
#define KUI_FINGER_FLICK_MS 300.0
/* A swipe that goes back starts this near the edge, and ends past this part of the window or this fast. */
#define KUI_BACK_EDGE 20.0
#define KUI_BACK_PART (1.0 / 3.0)
#define KUI_BACK_SPEED 0.3
/* Points a millisecond: slower is a stop, and faster gets lost. A UIScrollView stops with a finger that is slower
 * than 250 points a second, and Android lets a list glide from 50. */
#if defined(SDL_PLATFORM_ANDROID)
#define KUI_FLING_LEAST 0.05
#else
#define KUI_FLING_LEAST 0.25
#endif
#define KUI_FLING_MOST 8.0

/* ---- How a glide slows down ---- */

#if defined(SDL_PLATFORM_ANDROID)
/* Android's OverScroller, for a screen of one pixel a point: the glide's length and time follow from the speed,
 * and a fixed curve joins the two. */
#define KUI_ANDROID_RATE 2.3582017
#define KUI_ANDROID_DRAG (0.015 * 9.80665 * 39.37 * 160.0 * 0.84)

static double android_level(double speed) {
    return log(0.35 * fabs(speed) * 1000.0 / KUI_ANDROID_DRAG);
}

static double fling_ms(double speed) {
    return 1000.0 * exp(android_level(speed) / (KUI_ANDROID_RATE - 1.0));
}

static double fling_way(double speed, double t) {
    double length = KUI_ANDROID_DRAG * exp(KUI_ANDROID_RATE / (KUI_ANDROID_RATE - 1.0) * android_level(speed));
    double part = fmin(1.0, fmax(0.0, t / fling_ms(speed)));
    double low = 0.0, high = 1.0, x = part;
    for (int i = 0; i < 40; i++) {
        x = (low + high) * 0.5;
        double at = 3.0 * x * (1.0 - x) * ((1.0 - x) * 0.175 + x * 0.35) + x * x * x;
        if (fabs(at - part) < 1e-6) break;
        if (at < part) low = x;
        else high = x;
    }
    double done = 3.0 * x * (1.0 - x) * ((1.0 - x) * 0.5 + x) + x * x * x;
    return copysign(length * done, speed);
}
#else
/* UIScrollView's normal rate: the speed keeps 0.998 of itself every millisecond. */
#define KUI_FLING_DECAY 0.0020020027

static double fling_ms(double speed) {
    return fmax(0.0, log(fabs(speed) / 0.01) / KUI_FLING_DECAY);
}

static double fling_way(double speed, double t) {
    return speed / KUI_FLING_DECAY * (1.0 - exp(-KUI_FLING_DECAY * fmin(t, fling_ms(speed))));
}
#endif

/* ---- The edge on iOS: content follows a pull less and less, and springs back ---- */

/* UIScrollView's spring: what is left of a pull is (a + b * t) * exp(-t / 100 ms). Measured on iOS 27. */
#define KUI_SPRING 0.010

static double rubber(double pull, double size) {
    if (pull == 0.0 || size <= 0.0) return 0.0;
    return copysign(size * (1.0 - 1.0 / (fabs(pull) * 0.55 / size + 1.0)), pull);
}

static double unrubber(double shown, double size) {
    if (shown == 0.0 || size <= 0.0) return 0.0;
    double part = fmin(fabs(shown) / size, 0.95);
    return copysign((1.0 / (1.0 - part) - 1.0) * size / 0.55, shown);
}

/* Moves one axis for a frame drawn at `now`. The first frame starts the clock, as for a wheel's glide. */
void kui_fling_step(KuiFling *fling, double now, double *at) {
    if (fling->phase == KUI_FLING_NONE) return;
    if (fling->pending) {
        fling->pending = false;
        fling->start = now;
    }
    double t = now - fling->start;
    if (fling->phase == KUI_FLING_GLIDE) {
        *at = fling->from + fling_way(fling->speed, t);
        if (t >= fling_ms(fling->speed)) fling->phase = KUI_FLING_NONE;
        return;
    }
    fling->over = (fling->from + (fling->speed + KUI_SPRING * fling->from) * t) * exp(-KUI_SPRING * t);
    if (t > 60.0 && fabs(fling->over) < 0.25) *fling = (KuiFling){0};
}

/* Where a glide is for a frame that is being built. */
double kui_fling_at(const KuiFling *fling, double now, double at) {
    if (fling->phase != KUI_FLING_GLIDE || fling->pending) return at;
    return fling->from + fling_way(fling->speed, now - fling->start);
}

static double fling_speed(const KuiFling *fling, double now) {
    if (fling->phase != KUI_FLING_GLIDE) return 0.0;
    double t = fling->pending ? 0.0 : now - fling->start;
    return fling_way(fling->speed, t + 1.0) - fling_way(fling->speed, t);
}

/* Holds an offset within its range. A glide that meets the edge ends there, or bounces. */
void kui_fling_bound(const KuiAppRec *app, KuiFling *fling, double *at, double range) {
    double held = fmin(fmax(*at, 0.0), range);
    if (fling->phase == KUI_FLING_GLIDE && held != *at) {
        double speed = fling_speed(fling, app->time_ms);
        *fling = (KuiFling){0};
        if (app->finger_bounces && range > 0.0)
            *fling = (KuiFling){.phase = KUI_FLING_SPRING, .speed = speed, .start = app->time_ms};
    }
    *at = held;
}

/* ---- The finger ---- */

/* One axis of what a node scrolls. */
typedef struct Axis {
    double *at;
    KuiGlide *glide;
    KuiFling *fling;
    double range, size;
    double sign; /* 1 when the offset grows as the content moves left or up */
    bool own;    /* the engine holds the offset, not the app */
    bool bounces;
} Axis;

static bool axis_of(KuiAppRec *app, int index, bool across, Axis *axis) {
    KuiNodeRec *node = &app->nodes[index];
    uint64_t identity = node->hidden ? 0 : kui_node_identity(app, index);
    if (identity == 0) return false;
    bool field = node->kind == KUI_INPUT;
    if (!field && node->kind != KUI_SCROLL) return false;
    KuiScrollEntry *entry = field ? kui_scroll_find(app, identity)
                                  : kui_scroll_entry(app, identity, node->style.scroll_x, node->style.scroll_y);
    if (entry == NULL) return false;
    double range_x = entry->range_x, range_y = entry->range_y;
    if (!field) kui_scroll_ranges(app, index, &range_x, &range_y);
    *axis = (Axis){
        .at = across ? &entry->x : &entry->y,
        .glide = across ? &entry->glide_x : &entry->glide_y,
        .fling = across ? &entry->fling_x : &entry->fling_y,
        .range = across ? range_x : range_y,
        .size = across ? node->w : node->h,
        .sign = across && !field && kui_mirror_side(node, 0) != 0 ? -1.0 : 1.0,
        .own = field || (across ? entry->app_x : entry->app_y) == 0.0,
        .bounces = app->finger_bounces && !field,
    };
    return true;
}

static int view_index(KuiAppRec *app, uint64_t identity) {
    for (int i = 0; i < app->node_count; i++)
        if ((app->nodes[i].kind == KUI_SCROLL || app->nodes[i].kind == KUI_INPUT) && kui_node_identity(app, i) == identity) return i;
    return -1;
}

static void sample(KuiFinger *finger, double x, double y, double ms) {
    int most = (int)(sizeof(finger->when) / sizeof(finger->when[0]));
    if (finger->samples == most) {
        memmove(finger->when, finger->when + 1, sizeof(double) * (size_t)(most - 1));
        memmove(finger->to_x, finger->to_x + 1, sizeof(double) * (size_t)(most - 1));
        memmove(finger->to_y, finger->to_y + 1, sizeof(double) * (size_t)(most - 1));
        finger->samples--;
    }
    finger->when[finger->samples] = ms;
    finger->to_x[finger->samples] = x;
    finger->to_y[finger->samples++] = y;
}

/* Points a millisecond over the last movements: the slope of the line that fits them best. */
static double finger_speed(const KuiFinger *finger, double ms) {
    int last = finger->samples - 1;
    if (last < 1 || ms - finger->when[last] > KUI_FINGER_REST_MS) return 0.0;
    const double *to = finger->across ? finger->to_x : finger->to_y;
    double n = 0.0, st = 0.0, sp = 0.0, stt = 0.0, stp = 0.0;
    for (int i = last; i >= 0 && finger->when[last] - finger->when[i] <= KUI_FINGER_RECENT_MS; i--) {
        double t = finger->when[i] - finger->when[last], p = to[i] - to[last];
        n += 1.0;
        st += t;
        sp += p;
        stt += t * t;
        stp += t * p;
    }
    double spread = n * stt - st * st;
    return spread > 1e-6 ? (n * stp - st * sp) / spread : 0.0;
}

/* The view that a drag moves: the innermost one with room in that direction, or else the innermost that scrolls
 * at all, which then rests at its edge. -1 leaves the drag to the app. */
static int choose(KuiAppRec *app, bool across, double moved) {
    int resting = -1;
    for (int index = kui_hit_test(app, app->finger.x, app->finger.y); index >= 0; index = app->nodes[index].parent) {
        Axis axis;
        if (!axis_of(app, index, across, &axis)) continue;
        /* The system's own scroll view follows the finger here. */
        if (app->native_scrolls != NULL && kui_native_platform_scroll_has(app, index)) return -1;
        if (!axis.own) return index;
        if (axis.range < 0.5) continue;
        if (moved * axis.sign < 0.0 ? *axis.at < axis.range - 0.5 : *axis.at > 0.5) return index;
        if (resting < 0) resting = index;
    }
    return resting;
}

static double coast_speed(const KuiFinger *finger, double now) {
    double t = finger->coast_pending ? 0.0 : now - finger->start;
    return fling_way(finger->speed, t + 1.0) - fling_way(finger->speed, t);
}

/* A finger lands. True when it stops a list that was gliding: that touch is no press. */
bool kui_finger_down(KuiAppRec *app, double x, double y, double ms) {
    KuiFinger *finger = &app->finger;
    KuiFinger before = *finger;
    *finger = (KuiFinger){.state = KUI_FINGER_WAITS, .x = x, .y = y, .down = ms};
    sample(finger, x, y, ms);
    for (int index = kui_hit_test(app, x, y); index >= 0; index = app->nodes[index].parent) {
        for (int across = 0; across < 2; across++) {
            Axis axis;
            if (!axis_of(app, index, across != 0, &axis)) continue;
            uint64_t identity = kui_node_identity(app, index);
            bool coasts = before.coasting && before.view == identity && before.across == (across != 0);
            if (axis.fling->phase == KUI_FLING_NONE && !coasts) continue;
            finger->carried = coasts ? coast_speed(&before, app->time_ms) : fling_speed(axis.fling, app->time_ms);
            double over = axis.fling->over;
            *axis.fling = (KuiFling){.over = over, .pull = unrubber(over, axis.size)};
            finger->state = KUI_FINGER_SCROLLS;
            finger->across = across != 0;
            finger->view = identity;
            return true;
        }
    }
    return false;
}

/* The app keeps the drag of the finger that is down, sideways, up and down, or both. */
void kui_touch_hold(KuiApp handle, bool sideways, bool up_down) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return;
    app->finger.holds_x = app->finger.holds_x || sideways;
    app->finger.holds_y = app->finger.holds_y || up_down;
}

/* The scroll event that a finger makes, in the terms of a trackpad. */
static void scrolled(KuiAppRec *app, double moved, int phase, int momentum) {
    KuiFinger *finger = &app->finger;
    double dx = finger->across ? moved : 0.0, dy = finger->across ? 0.0 : moved;
    app->event_kind = KUI_EVENT_SCROLL;
    app->event_node = view_index(app, finger->view);
    app->event_wheel = (KuiWheel){.px = dx, .py = dy, .precise = true, .pixels = true, .finger = true,
                                  .phase = phase, .momentum = momentum};
    app->pointer_x = finger->x;
    app->pointer_y = finger->y;
    app->event_x = app->event_dx = -dx / 10.0;
    app->event_y = app->event_dy = dy / 10.0;
}

/* A swipe back starts at the edge where a line of text starts. */
static double inward(const KuiAppRec *app, double dx) { return app->mirrored ? -dx : dx; }

static bool at_edge(const KuiAppRec *app, double x) {
    return app->finger_edge_back && app->back_ready && (app->mirrored ? app->width - x : x) <= KUI_BACK_EDGE;
}

/* The finger of a swipe from the edge leaves, at `speed_out` toward the inside. True when it went far or fast enough to go back. */
bool kui_finger_back(KuiAppRec *app, double ms, double *speed_out) {
    KuiFinger *finger = &app->finger;
    double way = inward(app, finger->to_x[finger->samples - 1] - finger->x);
    double speed = *speed_out = inward(app, finger_speed(finger, ms));
    return way > 0.0 && speed > -KUI_BACK_SPEED && (way > app->width * KUI_BACK_PART || speed > KUI_BACK_SPEED);
}

void kui_pull_ready(KuiApp handle, const char *key) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app != NULL) SDL_strlcpy(app->pull_key, key != NULL ? key : "", sizeof(app->pull_key));
}

bool kui_finger_pulls(KuiAppRec *app, double x, double y) {
    int top = app->pull_key[0] != '\0' ? kui_node_index(app, app->pull_key) : -1;
    if (top < 0) return false;
    for (int index = kui_hover_test(app, x, y); index >= 0; index = app->nodes[index].parent) {
        Axis axis;
        if (axis_of(app, index, false, &axis) && *axis.at > 0.5) return false;
        if (index == top) return true;
    }
    return false;
}

/* The way counts from where the drag was decided, so the element does not jump. */
static void pulled(KuiAppRec *app, double way, double speed, bool left) {
    app->event_kind = KUI_EVENT_PULL;
    app->event_node = -1;
    app->event_x = left ? 1.0 : 0.0;
    app->event_y = fmax(0.0, way - KUI_FINGER_SLOP);
    app->event_dy = speed;
}

void kui_back_leave(KuiApp handle) {
#if defined(SDL_PLATFORM_ANDROID)
    KuiAppRec *app = kui_internal_app(handle);
    if (app != NULL && !app->headless) kui_android_leave();
#else
    (void)handle;
#endif
}

void kui_back_ready(KuiApp handle, bool ready) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app != NULL) app->back_ready = ready;
}

KuiFingerMove kui_finger_move(KuiAppRec *app, double x, double y, double ms) {
    KuiFinger *finger = &app->finger;
    sample(finger, x, y, ms);
    double dx = x - finger->x, dy = y - finger->y;
    if (finger->state == KUI_FINGER_WAITS) {
        if (hypot(dx, dy) <= KUI_FINGER_SLOP) return KUI_FINGER_APPS;
        bool across = fabs(dx) > fabs(dy);
        if (across && !finger->holds_x && inward(app, dx) > 0.0 && at_edge(app, finger->x)) {
            finger->state = KUI_FINGER_BACK;
            finger->across = true;
            kui_slide_follow(app, inward(app, dx) - KUI_FINGER_SLOP);
            return KUI_FINGER_TAKEN;
        }
        if (!across && dy > 0.0 && !finger->holds_y && kui_finger_pulls(app, finger->x, finger->y)) {
            finger->state = KUI_FINGER_PULLS;
            return KUI_FINGER_TAKEN;
        }
        int view = (across ? finger->holds_x : finger->holds_y) ? -1 : choose(app, across, across ? dx : dy);
        finger->state = view >= 0 ? KUI_FINGER_SCROLLS : KUI_FINGER_LEAVES;
        if (view < 0) return KUI_FINGER_APPS;
        finger->across = across;
        finger->view = kui_node_identity(app, view);
        /* Pulling a list down puts the keyboard on the screen away, unless the finger scrolls the field itself. The system
         * moves the keyboard of its own text view with the finger (platform/native_ui_uikit.m). */
#if defined(SDL_PLATFORM_IOS)
        const bool pulls = kui_uikit_text_pulls(app);
#else
        const bool pulls = false;
#endif
        if (!pulls && !across && dy > 0.0 && app->keyboard > 0.0 && app->focused >= 0 && app->focused != view)
            kui_clear_focus(app->handle);
        /* The content does not jump by what it took to decide. The rest of a fast first move counts. */
        double part = KUI_FINGER_SLOP / hypot(dx, dy);
        finger->x += dx * part;
        finger->y += dy * part;
        return KUI_FINGER_TAKEN;
    }
    if (finger->state == KUI_FINGER_BACK) {
        kui_slide_follow(app, inward(app, dx) - KUI_FINGER_SLOP);
        return KUI_FINGER_SILENT;
    }
    if (finger->state == KUI_FINGER_PULLS) {
        pulled(app, dy, 0.0, false);
        return KUI_FINGER_MOVES;
    }
    if (finger->state != KUI_FINGER_SCROLLS) return KUI_FINGER_APPS;
    finger->x = x;
    finger->y = y;
    scrolled(app, finger->across ? dx : dy, finger->moving ? 2 : 1, 0);
    finger->moving = true;
    return KUI_FINGER_MOVES;
}

/* The finger leaves. True when it scrolled or pulled, and then no element got a press or a swipe. */
bool kui_finger_up(KuiAppRec *app, double ms, bool canceled) {
    KuiFinger *finger = &app->finger;
    if (finger->state == KUI_FINGER_PULLS) {
        finger->state = KUI_FINGER_AWAY;
        pulled(app, canceled ? 0.0 : finger->to_y[finger->samples - 1] - finger->y, canceled ? 0.0 : finger_speed(finger, ms), true);
        return true;
    }
    bool scrolls = finger->state == KUI_FINGER_SCROLLS;
    finger->state = KUI_FINGER_AWAY;
    if (!scrolls) return false;
    double speed = canceled ? 0.0 : finger_speed(finger, ms);
    finger->speed = fabs(speed) < KUI_FLING_LEAST ? 0.0 : speed;
    /* A quick second flick adds to the first. After a slow drag the old speed is forgotten. */
    if (ms - finger->down > KUI_FINGER_FLICK_MS) finger->carried = 0.0;
    double x = finger->to_x[finger->samples - 1], y = finger->to_y[finger->samples - 1];
    double rest = finger->across ? x - finger->x : y - finger->y;
    finger->x = x;
    finger->y = y;
    scrolled(app, rest, 3, 0);
    return true;
}

/* What a scroll event of a finger does, unless the app prevents it. */
void kui_finger_scroll(KuiAppRec *app) {
    KuiFinger *finger = &app->finger;
    int index = app->event_node;
    Axis axis;
    if (index < 0 || index >= app->node_count || !axis_of(app, index, finger->across, &axis)) return;
    bool leaves = app->event_wheel.phase == 3;
    double speed = -finger->speed * axis.sign;
    if (leaves && speed != 0.0) {
        if (speed * finger->carried > 0.0) speed += finger->carried;
        speed = fmin(KUI_FLING_MOST, fmax(-KUI_FLING_MOST, speed));
    }
    if (!axis.own) {
        /* The app moves this list by the events, so the glide arrives as events too. */
        if (leaves && speed != 0.0) {
            finger->coasting = finger->coast_pending = true;
            finger->speed = speed;
            finger->covered = 0.0;
            finger->frame = app->frame;
        }
        return;
    }
    axis.glide->active = false;
    KuiFling *fling = axis.fling;
    double moved = finger->across ? app->event_wheel.px : app->event_wheel.py;
    if (moved != 0.0) {
        double wanted = *axis.at + fling->pull - moved * axis.sign;
        *axis.at = fmin(fmax(wanted, 0.0), axis.range);
        *fling = (KuiFling){.pull = axis.bounces ? wanted - *axis.at : 0.0};
        fling->over = rubber(fling->pull, axis.size);
    }
    if (leaves) {
        /* A list that is thrown past its edge flies on before it comes back. */
        if (fling->over != 0.0) *fling = (KuiFling){.phase = KUI_FLING_SPRING, .pending = true, .from = fling->over, .over = fling->over, .speed = speed};
        else if (speed != 0.0) *fling = (KuiFling){.phase = KUI_FLING_GLIDE, .pending = true, .from = *axis.at, .speed = speed};
    }
}

/* The next step of a glide for a list that the app moves: one event a frame. */
bool kui_finger_coasts(KuiAppRec *app) {
    KuiFinger *finger = &app->finger;
    if (!finger->coasting || finger->frame == app->frame) return false;
    finger->frame = app->frame;
    int index = view_index(app, finger->view);
    if (index < 0) {
        finger->coasting = false;
        return false;
    }
    if (finger->coast_pending) {
        finger->coast_pending = false;
        finger->start = app->time_ms;
    }
    double t = app->time_ms - finger->start, way = fling_way(finger->speed, t);
    double sign = finger->across && kui_mirror_side(&app->nodes[index], 0) != 0 ? -1.0 : 1.0;
    bool done = t >= fling_ms(finger->speed);
    double moved = -(way - finger->covered) * sign;
    finger->covered = way;
    finger->coasting = !done;
    scrolled(app, moved, 0, done ? 3 : 2);
    return true;
}

/* ---- Something dragged to the edge of a list ---- */

/* The list scrolls while the pointer is this near its edge, in points, and at most a quarter of its size. */
#define KUI_DRAG_EDGE 48.0
/* Points a millisecond at the edge itself. */
#define KUI_DRAG_SPEED 0.9

/* From -1 at the low edge and before it to 1 at the high one, and 0 between the two. */
static double edge_pull(double at, double low, double size) {
    double room = fmin(KUI_DRAG_EDGE, size * 0.25);
    if (room < 1.0) return 0.0;
    if (at < low + room) return -fmin(1.0, (low + room - at) / room);
    return at > low + size - room ? fmin(1.0, (at - (low + size - room)) / room) : 0.0;
}

bool kui_drag_scroll(KuiApp handle, const char *key, double x, double y, double elapsed_ms) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return false;
    int start = kui_node_index(app, key);
    x = kui_mirror_to_window(app, NULL, x);
    bool moves = false;
    for (int across = 0; across < 2; across++) {
        for (int index = start; index >= 0; index = app->nodes[index].parent) {
            Axis axis;
            if (!axis_of(app, index, across != 0, &axis) || !axis.own || axis.range < 0.5) continue;
            const KuiNodeRec *view = &app->nodes[index];
            double pull = across ? edge_pull(x, view->x, view->w) : edge_pull(y, view->y, view->h);
            double next = *axis.at + pull * axis.sign * KUI_DRAG_SPEED * fmax(0.0, fmin(elapsed_ms, 50.0));
            next = fmin(fmax(next, 0.0), axis.range);
            bool more = pull * axis.sign < 0.0 ? *axis.at > 0.0 : pull != 0.0 && *axis.at < axis.range;
            if (!more) continue;
            axis.glide->active = false;
            *axis.fling = (KuiFling){0};
            *axis.at = next;
            moves = true;
            break;
        }
    }
    return moves;
}
