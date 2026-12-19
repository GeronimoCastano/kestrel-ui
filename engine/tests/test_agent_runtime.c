#include "kui/kui.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static double monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1.0e6;
}

struct Wake {
    KuiApp app;
    int delay_ms;
    int msg;
    void *data;
    bool stop;
};

static void *wake_later(void *opaque) {
    struct Wake *wake = opaque;
    usleep((useconds_t)wake->delay_ms * 1000u);
    if (wake->stop) kui_app_stop(wake->app);
    else kui_app_post(wake->app, wake->msg, wake->data);
    return NULL;
}

int main(void) {
    CHECK(!kui_app_is_agent(0));
    CHECK(!kui_app_wait_event(0));
    CHECK(kui_app_timer_every(0, 10.0, 1) == 0);
    kui_app_timer_cancel(0, 1);
    kui_app_destroy(0);

    KuiApp agent = kui_app_create_agent("runtime-test");
    CHECK(agent != 0);
    CHECK(kui_app_running(agent));
    CHECK(kui_app_is_agent(agent));
    CHECK(!kui_app_headless(agent));
    CHECK(kui_app_native_window(agent) == NULL);
    CHECK(kui_event_timer(agent) == 0);
    CHECK(kui_event_missed(agent) == 0);

    CHECK(kui_app_timer_every(agent, 0.0, 1) == 0);
    CHECK(kui_app_timer_every(agent, -0.5, 1) == 0);
    CHECK(kui_app_timer_every(agent, NAN, 1) == 0);
    CHECK(kui_app_timer_every(agent, INFINITY, 1) == 0);
    int ids[32];
    for (int i = 0; i < 32; i++) {
        ids[i] = kui_app_timer_every(agent, 600000.0, 100 + i);
        CHECK(ids[i] > 0);
        if (i > 0) CHECK(ids[i] != ids[i - 1]);
    }
    CHECK(kui_app_timer_every(agent, 600000.0, 999) == 0);
    kui_app_timer_cancel(agent, ids[0]);
    kui_app_timer_cancel(agent, ids[31]);
    kui_app_timer_cancel(agent, 999999);
    int replacement = kui_app_timer_every(agent, 600000.0, 555);
    CHECK(replacement > ids[31]);
    for (int i = 1; i < 31; i++) kui_app_timer_cancel(agent, ids[i]);
    kui_app_timer_cancel(agent, replacement);
    CHECK(kui_event_timer(agent) == 0);

    const int heartbeat = 4101;
    int timer = kui_app_timer_every(agent, 22.0, heartbeat);
    CHECK(timer > 0);
    double start = monotonic_ms();
    bool got = kui_app_wait_event(agent);
    double elapsed = monotonic_ms() - start;
    CHECK(got);
    CHECK(kui_event_is(agent, KUI_EVENT_TIMER));
    CHECK(!kui_event_is(agent, KUI_EVENT_WORKER));
    CHECK(kui_event_msg(agent) == heartbeat);
    CHECK(kui_event_timer(agent) == timer);
    CHECK(kui_event_missed(agent) >= 1);
    CHECK(kui_event_data(agent) == NULL);
    CHECK(elapsed >= 12.0 && elapsed < 1000.0);
    kui_app_timer_cancel(agent, timer);

    static int payload = 73;
    struct Wake post = {.app = agent, .delay_ms = 55, .msg = 777, .data = &payload, .stop = false};
    pthread_t thread;
    CHECK(pthread_create(&thread, NULL, wake_later, &post) == 0);
    start = monotonic_ms();
    got = kui_app_wait_event(agent);
    elapsed = monotonic_ms() - start;
    CHECK(got);
    CHECK(kui_event_is(agent, KUI_EVENT_WORKER));
    CHECK(kui_event_msg(agent) == 777);
    CHECK(kui_event_data(agent) == &payload);
    CHECK(kui_event_timer(agent) == 0);
    CHECK(kui_event_missed(agent) == 0);
    CHECK(elapsed >= 35.0 && elapsed < 1500.0);
    pthread_join(thread, NULL);

    /* A cancelled timer cannot preempt a later worker wake. */
    int cancelled = kui_app_timer_every(agent, 12.0, 888);
    CHECK(cancelled > 0);
    kui_app_timer_cancel(agent, cancelled);
    struct Wake late = {.app = agent, .delay_ms = 60, .msg = 778, .data = NULL, .stop = false};
    CHECK(pthread_create(&thread, NULL, wake_later, &late) == 0);
    CHECK(kui_app_wait_event(agent));
    CHECK(kui_event_is(agent, KUI_EVENT_WORKER) && kui_event_msg(agent) == 778);
    pthread_join(thread, NULL);

    /* One event carries skipped periods; the next delivery keeps the period's future phase. */
    int coalesce = kui_app_timer_every(agent, 14.0, 922);
    CHECK(coalesce > 0);
    usleep(61000);
    start = monotonic_ms();
    got = kui_app_wait_event(agent);
    elapsed = monotonic_ms() - start;
    CHECK(got && kui_event_is(agent, KUI_EVENT_TIMER));
    CHECK(kui_event_timer(agent) == coalesce && kui_event_msg(agent) == 922);
    CHECK(kui_event_missed(agent) >= 2);
    CHECK(elapsed < 100.0);
    start = monotonic_ms();
    got = kui_app_wait_event(agent);
    elapsed = monotonic_ms() - start;
    CHECK(got && kui_event_is(agent, KUI_EVENT_TIMER));
    CHECK(kui_event_timer(agent) == coalesce && kui_event_msg(agent) == 922);
    CHECK(kui_event_missed(agent) >= 1);
    CHECK(elapsed >= 0.0 && elapsed < 1000.0);
    kui_app_timer_cancel(agent, coalesce);

    struct Wake halt = {.app = agent, .delay_ms = 42, .stop = true};
    CHECK(pthread_create(&thread, NULL, wake_later, &halt) == 0);
    start = monotonic_ms();
    got = kui_app_wait_event(agent);
    elapsed = monotonic_ms() - start;
    pthread_join(thread, NULL);
    CHECK(!got);
    CHECK(!kui_app_running(agent));
    CHECK(elapsed >= 22.0 && elapsed < 1500.0);
    kui_app_destroy(agent);

    /* The event subsystem is released cleanly and another windowless process can start. */
    KuiApp second = kui_app_create_agent(NULL);
    CHECK(second != 0 && kui_app_is_agent(second) && kui_app_native_window(second) == NULL);
    kui_app_destroy(second);
    if (failures != 0) {
        fprintf(stderr, "%d agent runtime assertions failed\n", failures);
        return 1;
    }
    printf("agent runtime assertions passed\n");
    return 0;
}
