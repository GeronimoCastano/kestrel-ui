#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
            failures++;                                                         \
        }                                                                       \
    } while (0)

int main(void) {
    int offset = kui_local_utc_offset();
    CHECK(offset > -14 * 3600 && offset < 14 * 3600);
    CHECK(offset % 60 == 0);
#if !defined(_WIN32)
    /* A fixed frame step keeps the frame clock moving after the app ticks it itself;
     * a hidden run of a spring or a wheel glide then sees a real delta on every frame. */
    setenv("KUI_FRAME_MS", "20", 1);
    KuiApp app = kui_app_create("clock-frame", 120, 80, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app != 0) {
        for (int i = 0; i < 3; i++) {
            kui_frame_begin(app);
            kui_frame_end(app);
            kui_app_wait_frame(app);
        }
        double before = kui_frame_time_ms(app);
        kui_app_tick(app, 5.0);
        kui_frame_begin(app);
        kui_frame_end(app);
        kui_app_wait_frame(app);
        CHECK(kui_frame_time_ms(app) > before + 1.0);
        kui_app_destroy(app);
    }
    /* The wait paces at the display's refresh rate, and a target can only be set within it;
     * this is what lets a 360 Hz panel run at 360 instead of a fixed 60 or 120. */
    KuiApp pacing = kui_app_create("refresh-pacing", 120, 80, KUI_APP_HEADLESS);
    CHECK(pacing != 0);
    if (pacing != 0) {
        int rate = kui_app_refresh_rate(pacing);
        CHECK(rate >= 24 && rate <= 1000);
        CHECK(kui_app_set_target_hz(pacing, rate));
        double interval = kui_app_frame_interval(pacing);
        double expected = 1000.0 / (double)rate;
        CHECK(interval > expected - 0.01 && interval < expected + 0.01);
        if (rate < 1000) CHECK(!kui_app_set_target_hz(pacing, rate + 1));
        CHECK(!kui_app_set_target_hz(pacing, 23));
        kui_app_destroy(pacing);
    }
    unsetenv("KUI_FRAME_MS");
    /* POSIX zone strings take the opposite sign: UTC+5:30 is written "XXX-5:30". */
    setenv("TZ", "UTC0", 1);
    tzset();
    CHECK(kui_local_utc_offset() == 0);
    setenv("TZ", "XXX-5:30", 1);
    tzset();
    CHECK(kui_local_utc_offset() == 19800);
    setenv("TZ", "XXX+3", 1);
    tzset();
    CHECK(kui_local_utc_offset() == -10800);
    unsetenv("TZ");
    tzset();
#endif
    if (failures == 0) printf("clock tests passed\n");
    return failures != 0;
}
