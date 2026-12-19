#include "kui/kui.h"
#include "kui/kui_worker.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct Work {
    KuiApp app;
    volatile int value;
    volatile int done;
} Work;

static void compute(void *user) {
    Work *work = user;
    unsigned long long total = 0;
    for (int i = 0; i < 4000000; i++) total += (unsigned long long)i;
    work->value = (int)(total % 97);
    for (int i = 0; i < 3; i++) {
        kui_app_post(work->app, 42, (void *)(long)(i + 1));
    }
    work->done = 1;
    SDL_Delay(20);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("worker", 320, 200, KUI_APP_HEADLESS);
    if (app == 0) return 1;
    Work work = {0};
    work.app = app;
    KuiWorker worker = kui_worker_start(compute, &work);
    if (worker == NULL) {
        fprintf(stderr, "worker did not start\n");
        return 1;
    }
    int ticks = 0;
    while (kui_worker_running(worker)) {
        ticks++;
        SDL_Delay(1);
    }
    kui_worker_join(worker);
    int messages = 0;
    while (kui_event_poll(app, 1.0)) {
        if (kui_event_is(app, KUI_EVENT_WORKER) && kui_event_msg(app) == 42 &&
            kui_event_data(app) != NULL) messages++;
    }
    kui_app_destroy(app);
    if (messages != 3) {
        fprintf(stderr, "worker posted %d of 3 messages\n", messages);
        return 1;
    }
    if (!work.done || ticks < 1) {
        fprintf(stderr, "worker did not finish independently\n");
        return 1;
    }
    printf("worker tests passed\n");
    return 0;
}
