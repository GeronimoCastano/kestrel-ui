/* The springs of SwiftUI: a duration and a bounce from 0 (none) to 1. The frequency is 2 pi / duration and the damping
 * 1 - bounce, as in Apple's Spring(duration:bounce:). */
#include "../internal.h"

#include <math.h>

/* A spring rests when exp(-REST) is left of its way, a ten-thousandth. */
#define REST 9.2
#define TURN 6.283185307179586

static double damping(double bounce) { return 1.0 - fmin(fmax(bounce, 0.0), 0.9); }

/* How many durations pass until it rests. */
double kui_spring_length(double bounce) { return REST / (TURN * damping(bounce)); }

/* The share of its way a spring has gone that set off from rest. `t` runs from 0 to 1 until it rests. */
double kui_spring_at(double bounce, double t) {
    if (t <= 0.0) return 0.0;
    if (t >= 1.0) return 1.0;
    double z = damping(bounce), at = t * REST / z;
    if (z > 0.999) return 1.0 - (1.0 + at) * exp(-at);
    double d = sqrt(1.0 - z * z);
    return 1.0 - exp(-z * at) * (cos(d * at) + z / d * sin(d * at));
}

/* How far a spring goes that sets off at a speed of 1 and has nowhere to go, as a share of its whole time. */
double kui_spring_carry(double bounce, double t) {
    if (t <= 0.0 || t >= 1.0) return 0.0;
    double z = damping(bounce), full = REST / z, at = t * full;
    if (z > 0.999) return at * exp(-at) / full;
    double d = sqrt(1.0 - z * z);
    return exp(-z * at) * sin(d * at) / (d * full);
}
