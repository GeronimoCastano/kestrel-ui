/* The springs of kui_transition_ease, and the way to a place in a list, checked against Apple's closed forms. */
#include "../src/internal.h"

#include <math.h>
#include <stdio.h>

static int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
            failures++;                                                         \
        }                                                                       \
    } while (0)

/* Where SwiftUI's spring of 1 second stands at `seconds`, from the equation of motion in small steps. */
static double moved(double bounce, double speed, double way, double seconds) {
    double w = 6.283185307179586, x = 0.0, v = speed, step = 1e-5;
    for (double t = 0.0; t < seconds; t += step) {
        v += (w * w * (way - x) - 2.0 * (1.0 - bounce) * w * v) * step;
        x += v * step;
    }
    return x;
}

int main(void) {
    double bounces[] = {0.0, 0.15, 0.3};
    for (int b = 0; b < 3; b++) {
        float curve[4] = {KUI_SPRING_MARK, (float)bounces[b], 0.0f, 0.0f};
        double length = kui_spring_length(bounces[b]);
        for (double at = 0.1; at < 1.3; at += 0.2) {
            double eased = kui_transition_ease(8, curve, 0, 0, at / length);
            CHECK(fabs(eased - moved(bounces[b], 0.0, 1.0, at)) < 0.001);
            double carried = kui_spring_carry(bounces[b], at / length) * length * 3.0;
            CHECK(fabs(carried - moved(bounces[b], 3.0, 0.0, at)) < 0.001);
        }
        CHECK(kui_transition_ease(8, curve, 0, 0, 1.0) == 1.0);
        CHECK(fabs(kui_transition_ease(8, curve, 0, 0, 0.999) - 1.0) < 0.002);
    }
    /* A way to a place in a list takes the curve of the app, here the one that UIScrollView was measured to take. */
    KuiGlide way = {.active = true, .to = 1000.0, .ms = 300.0, .curved = true, .curve = {0.333f, 0.0f, 0.667f, 1.0f}};
    double measured[][2] = {{33.3, 41.3}, {83.3, 202.0}, {150.0, 530.0}, {200.0, 775.3}, {250.0, 947.3}};
    for (int i = 0; i < 5; i++) CHECK(fabs(kui_glide_at(&way, measured[i][0] + 5.6) - measured[i][1]) < 30.0);
    return failures != 0;
}
