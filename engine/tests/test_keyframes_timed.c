/* CSS-timed keyframes. Each case runs one box at base opacity 0.2 through a fixed clock and reads the
 * opacity it shows at a chosen time, so every rule (delay, fill, iteration count, direction, play state,
 * per-segment easing and uneven offsets) has a value to check against. */
#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

#define BASE 0.2
#define TREE_PATH "/tmp/kui-keyframes-timed.json"
#define SNAPSHOT_PATH "/tmp/kui-keyframes-timed.png"

static double opacity_in_tree(void) {
    FILE *file = fopen(TREE_PATH, "rb");
    if (file == NULL) return -1.0;
    char buffer[8192];
    size_t length = fread(buffer, 1, sizeof(buffer) - 1, file);
    buffer[length] = '\0';
    fclose(file);
    /* The tree writes only values that differ from the defaults, so a missing key means full opacity. */
    const char *key = strstr(buffer, "\"opacity\":");
    return key != NULL ? atof(key + 10) : 1.0;
}

/* One box at BASE opacity, its timed run started on the first frame, read after `at_ms` of clock. */
static double opacity_at(const double *values, int count, double duration, const double *timing,
                         int timing_count, double at_ms) {
    KuiApp app = kui_app_create("keyframes timed", 64, 64, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return -2.0;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode box = kui_node(app, KUI_BOX, root, "fade");
    kui_node_f32(app, box, KUI_PROP_WIDTH, 10.0);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 10.0);
    kui_node_f32(app, box, KUI_PROP_OPACITY, BASE);
    kui_node_keyframes_timed(app, box, KUI_PROP_OPACITY, values, count, duration, timing, timing_count);
    kui_app_tick(app, at_ms);
    kui_frame_end(app);
    CHECK(kui_tree_json(app, TREE_PATH) == 1);
    double value = opacity_in_tree();
    kui_app_destroy(app);
    return value;
}

static void expect_opacity(const char *name, double got, double want) {
    if (fabs(got - want) > 0.01) {
        fprintf(stderr, "FAIL %s: opacity %.4f, want %.4f\n", name, got, want);
        failures++;
    }
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    const double two[2] = {0.0, 1.0};
    const double three[3] = {0.0, 1.0, 0.0};

    /* Delay: before the start the base shows, the run covers the middle, and a run with no fill ends
     * back at the base. */
    const double delayed[5] = {50.0, 1.0, 0.0, 0.0, 0.0};
    expect_opacity("delay before start", opacity_at(two, 2, 100.0, delayed, 5, 25.0), BASE);
    expect_opacity("delay midway", opacity_at(two, 2, 100.0, delayed, 5, 100.0), 0.5);
    expect_opacity("no fill after end", opacity_at(two, 2, 100.0, delayed, 5, 160.0), BASE);

    {
        KuiApp held = kui_app_create("held", 64, 64, KUI_APP_HEADLESS);
        const double timing[] = {0, 1, 0, 2, 0};
        for (int frame = 0; frame < 3; frame++) {
            kui_frame_begin(held);
            KuiNode n = kui_node(held, KUI_BOX, 0, "box");
            kui_node_f32(held, n, KUI_PROP_OPACITY, .2);
            if (!frame) kui_node_keyframes_timed(held, n, KUI_PROP_OPACITY, two, 2, 100, timing, 5);
            if (frame == 2) kui_node_cancel_animation(held, n, KUI_PROP_OPACITY);
            kui_app_tick(held, 150);
            expect_opacity("forwards fill across rebuild", kui_node_get_f32(held, n, KUI_PROP_OPACITY), frame == 2 ? .2 : 1);
            if (kui_node_animating(held, n, KUI_PROP_OPACITY)) failures++;
            kui_frame_end(held);
        }
        kui_app_destroy(held);
    }
    {
        /* Cancelling a running animation, as a hover ending does, shows the declared value in
         * that same frame rather than freezing the animated one. */
        KuiApp live = kui_app_create("live", 64, 64, KUI_APP_HEADLESS);
        const double timing[] = {0, 1, 0, 2, 0};
        for (int frame = 0; frame < 2; frame++) {
            kui_frame_begin(live);
            KuiNode n = kui_node(live, KUI_BOX, 0, "box");
            kui_node_f32(live, n, KUI_PROP_OPACITY, .2);
            if (!frame) kui_node_keyframes_timed(live, n, KUI_PROP_OPACITY, two, 2, 100, timing, 5);
            if (frame) kui_node_cancel_animation(live, n, KUI_PROP_OPACITY);
            kui_app_tick(live, 50);
            expect_opacity("cancel shows the declared value", kui_node_get_f32(live, n, KUI_PROP_OPACITY),
                           frame ? .2 : .5);
            kui_frame_end(live);
        }
        kui_app_destroy(live);
    }
    /* Fill: forwards keeps the last stop; backwards shows the first stop during the delay. */
    const double forwards[5] = {50.0, 1.0, 0.0, 2.0, 0.0};
    expect_opacity("forwards fill holds the end", opacity_at(two, 2, 100.0, forwards, 5, 200.0), 1.0);
    const double backwards[5] = {50.0, 1.0, 0.0, 1.0, 0.0};
    expect_opacity("backwards fill shows the start", opacity_at(two, 2, 100.0, backwards, 5, 25.0), 0.0);

    /* Iterations: a whole count ends on the last stop; a fraction ends mid-cycle. */
    const double twice[5] = {0.0, 2.0, 0.0, 2.0, 0.0};
    expect_opacity("second iteration midway", opacity_at(two, 2, 100.0, twice, 5, 150.0), 0.5);
    expect_opacity("two iterations end on the last stop", opacity_at(two, 2, 100.0, twice, 5, 250.0), 1.0);
    const double fractional[5] = {0.0, 1.5, 0.0, 2.0, 0.0};
    expect_opacity("1.5 iterations stop mid-cycle", opacity_at(two, 2, 100.0, fractional, 5, 200.0), 0.5);

    /* Direction: reverse plays the path backwards; alternate flips every other iteration. */
    const double reversed[5] = {0.0, 1.0, 1.0, 0.0, 0.0};
    expect_opacity("reverse starts at the end", opacity_at(two, 2, 100.0, reversed, 5, 25.0), 0.75);
    const double alternate[5] = {0.0, -1.0, 2.0, 0.0, 0.0};
    expect_opacity("alternate first iteration", opacity_at(two, 2, 100.0, alternate, 5, 50.0), 0.5);
    expect_opacity("alternate second iteration", opacity_at(two, 2, 100.0, alternate, 5, 125.0), 0.75);
    expect_opacity("alternate third iteration", opacity_at(two, 2, 100.0, alternate, 5, 175.0), 0.25);

    /* Play state: a run that starts paused stays at its first position, so it shows the first stop. */
    const double paused[5] = {0.0, 1.0, 0.0, 0.0, 1.0};
    expect_opacity("paused holds the first stop", opacity_at(two, 2, 100.0, paused, 5, 60.0), 0.0);
    const double pausedDelay[5] = {30.0, 1.0, 0.0, 0.0, 1.0};
    expect_opacity("paused in the delay shows base", opacity_at(two, 2, 100.0, pausedDelay, 5, 60.0), BASE);

    /* Per-segment easing: segment 0 is steps(1, jump-end) and holds 0 until its end; segment 1 is linear.
     * The timing layout carries KUI_TIMING_OFFSET_SLOTS offsets from KUI_TIMING_OFFSETS, then the
     * segments from KUI_TIMING_SEGMENTS. */
    double stepped[36] = {0.0, 1.0, 0.0, 2.0, 0.0,
                          /* offsets: 0, 0.5, 1 for the three stops, the rest unused */
                          0.0, 0.5, 1.0};
    stepped[KUI_TIMING_SEGMENTS] = 9.0;      /* easing: steps() */
    stepped[KUI_TIMING_SEGMENTS + 1] = 1.0;  /* one step */
    stepped[KUI_TIMING_SEGMENTS + 2] = 0.0;  /* jump end */
    stepped[KUI_TIMING_SEGMENTS + 7] = 0.0;  /* second segment: linear */
    expect_opacity("steps segment holds", opacity_at(three, 3, 100.0, stepped, 36, 25.0), 0.0);
    expect_opacity("steps segment before its end", opacity_at(three, 3, 100.0, stepped, 36, 45.0), 0.0);
    expect_opacity("linear segment after it", opacity_at(three, 3, 100.0, stepped, 36, 75.0), 0.5);

    /* Cubic-bezier easing (0.8, 0, 1, 1) is ease-in: at the segment midpoint the value sits well below half. */
    double bezier[28] = {0.0, 1.0, 0.0, 2.0, 0.0, 0.0, 1.0};
    bezier[KUI_TIMING_SEGMENTS] = 8.0;      /* easing: cubic-bezier */
    bezier[KUI_TIMING_SEGMENTS + 3] = 0.8;
    bezier[KUI_TIMING_SEGMENTS + 4] = 0.0;
    bezier[KUI_TIMING_SEGMENTS + 5] = 1.0;
    bezier[KUI_TIMING_SEGMENTS + 6] = 1.0;
    double eased = opacity_at(two, 2, 100.0, bezier, 28, 50.0);
    CHECK(eased > 0.10 && eased < 0.25);

    /* Uneven offsets: stops 0, 1, 0.5 at 0, 25 and 100 per cent. */
    const double uneven_values[3] = {0.0, 1.0, 0.5};
    const double uneven[8] = {0.0, 1.0, 0.0, 2.0, 0.0, 0.0, 0.25, 1.0};
    expect_opacity("first uneven segment", opacity_at(uneven_values, 3, 100.0, uneven, 8, 12.5), 0.5);
    expect_opacity("second uneven segment", opacity_at(uneven_values, 3, 100.0, uneven, 8, 62.5), 0.75);

    /* A long track: twenty stops, no cap. Stops alternate 0 and 1 at even offsets, so the last
     * segment runs from stop 18 (0) to stop 19 (1). Its offsets take twenty slots and its segments
     * follow them: segment 18 is steps(1, jump-end) and holds 0 to the end of the run. */
    double long_values[20];
    for (int i = 0; i < 20; i++) long_values[i] = (double)(i % 2);
    double long_timing[KUI_TIMING_OFFSETS + 20 + 19 * 7] = {0.0, 1.0, 0.0, 2.0, 0.0};
    for (int i = 0; i < 20; i++) long_timing[KUI_TIMING_OFFSETS + i] = i / 19.0;
    long_timing[KUI_TIMING_OFFSETS + 20 + 18 * 7] = 9.0;
    long_timing[KUI_TIMING_OFFSETS + 20 + 18 * 7 + 1] = 1.0;
    int long_count = (int)(sizeof(long_timing) / sizeof(long_timing[0]));
    /* Inside the last segment, past stop 18 at 94.7%: the stepped segment holds stop 18's 0. */
    expect_opacity("twentieth stop's segment is stepped", opacity_at(long_values, 20, 1900.0, long_timing, long_count, 1850.0), 0.0);
    /* Segment 17 (stop 17's 1 to stop 18's 0) stays linear: halfway it shows 0.5. */
    expect_opacity("long track keeps every stop", opacity_at(long_values, 20, 1900.0, long_timing, long_count, 1750.0), 0.5);
    /* With fill forwards the run ends on the twentieth stop. */
    expect_opacity("long track ends on its last stop", opacity_at(long_values, 20, 1900.0, long_timing, long_count, 2500.0), 1.0);

    /* Colour: a delayed colour run is halfway between red and blue at 50 ms into its 100 ms. */
    KuiApp app = kui_app_create("timed colour", 100, 60, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app != 0) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        KuiNode box = kui_node(app, KUI_BOX, root, "tint");
        kui_node_f32(app, box, KUI_PROP_WIDTH, 100.0);
        kui_node_f32(app, box, KUI_PROP_HEIGHT, 60.0);
        kui_node_color(app, box, KUI_PROP_FILL, 0xFF0000FFu);
        const double colours[2] = {(double)0xFF0000FFu, (double)0x0000FFFFu};
        const double timing[5] = {20.0, 1.0, 0.0, 2.0, 0.0};
        kui_node_keyframes_color_timed(app, box, KUI_PROP_FILL, colours, 2, 100.0, timing, 5);
        kui_app_tick(app, 70.0);
        kui_frame_end(app);
        CHECK(kui_snapshot(app, SNAPSHOT_PATH) == 1);
        SDL_Surface *surface = SDL_LoadPNG(SNAPSHOT_PATH);
        CHECK(surface != NULL);
        if (surface != NULL) {
            Uint8 r = 0, g = 0, b = 0, a = 0;
            CHECK(SDL_ReadSurfacePixel(surface, 50, 30, &r, &g, &b, &a));
            CHECK(abs((int)r - 128) <= 6 && g <= 3 && abs((int)b - 128) <= 6 && a == 255);
            SDL_DestroySurface(surface);
        }
        remove(SNAPSHOT_PATH);
        kui_app_destroy(app);
    }
    remove(TREE_PATH);

    if (failures) {
        fprintf(stderr, "%d timed keyframe checks failed\n", failures);
        return 1;
    }
    puts("timed keyframe tests passed");
    return 0;
}
