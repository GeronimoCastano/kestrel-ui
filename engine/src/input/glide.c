/* The motion of a mouse wheel notch. A browser eases each notch instead of jumping to where it
 * ends, so a wheel looks as continuous as a trackpad. The curve and its durations are Chromium's
 * (cc/animation/scroll_offset_animation_curve.cc, the kInverseDelta behaviour). */
#include "../internal.h"

#include <math.h>

static double bezier(double a, double b, double t) {
    double u = 1.0 - t;
    return 3.0 * u * u * t * a + 3.0 * u * t * t * b + t * t * t;
}

/* Where the glide is at a time. One that has not been drawn yet is where it starts. */
double kui_glide_at(const KuiGlide *glide, double now) {
    if (glide->pending) return glide->from;
    double progress = glide->ms > 0.0 ? (now - glide->start) / glide->ms : 1.0;
    if (progress <= 0.0) return glide->from;
    if (progress >= 1.0) return glide->to;
    double low = 0.0, high = 1.0, t = progress;
    for (int i = 0; i < 40; i++) {
        double x = bezier(0.42, 0.58, t);
        if (fabs(x - progress) < 1e-5) break;
        if (x < progress) low = t;
        else high = t;
        t = (low + high) * 0.5;
    }
    return glide->from + (glide->to - glide->from) * bezier(glide->y1, 1.0, t);
}

/* Aims the glide at `goal`: 200 ms for 120 px or less, down to 100 ms for 480 px or more. A notch
 * that arrives during a glide keeps its speed, so a fast roll does not stutter. */
void kui_glide_to(KuiGlide *glide, double here, double goal, double now) {
    double distance = fabs(goal - here);
    if (distance < 0.01) {
        glide->active = false;
        return;
    }
    bool moving = glide->active && !glide->pending;
    double speed = moving ? kui_glide_at(glide, now + 1.0) - kui_glide_at(glide, now) : 0.0;
    double ms = fmin(fmax(14.0 - distance / 60.0, 6.0), 12.0) / 60.0 * 1000.0;
    if (fabs(speed) > 1e-4) ms = fmin(ms, distance / fabs(speed) * 2.5);
    double slope = speed * (goal > here ? 1.0 : -1.0) * ms / distance;
    *glide = (KuiGlide){.active = true, .pending = !moving, .from = here, .to = goal, .start = now, .ms = ms,
                        .y1 = 0.42 * fmin(fmax(slope, -1000.0), 1000.0)};
}

/* Moves `value` along the glide for a frame drawn at `now`. The first frame starts the clock,
 * because an app that was idle may not have advanced it since its last frame. */
void kui_glide_step(KuiGlide *glide, double now, double *value) {
    if (!glide->active) return;
    if (glide->pending) {
        glide->pending = false;
        glide->start = now;
    }
    *value = kui_glide_at(glide, now);
    if (now - glide->start >= glide->ms) {
        *value = glide->to;
        glide->active = false;
    }
}
