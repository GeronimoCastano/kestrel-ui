#include "kui/kui_worker.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

struct KuiWorkerRec {
    SDL_Thread *thread;
    KuiWorkerFn fn;
    void *user;
    SDL_AtomicInt done;
};

static int worker_main(void *data) {
    struct KuiWorkerRec *worker = data;
    worker->fn(worker->user);
    SDL_SetAtomicInt(&worker->done, 1);
    return 0;
}

KuiWorker kui_worker_start(KuiWorkerFn fn, void *user) {
    if (fn == NULL) {
        return NULL;
    }
    struct KuiWorkerRec *worker = calloc(1, sizeof(*worker));
    if (worker == NULL) {
        return NULL;
    }
    worker->fn = fn;
    worker->user = user;
    worker->thread = SDL_CreateThread(worker_main, "kui-worker", worker);
    if (worker->thread == NULL) {
        free(worker);
        return NULL;
    }
    return worker;
}

bool kui_worker_running(KuiWorker worker) {
    return worker != NULL && SDL_GetAtomicInt(&worker->done) == 0;
}

void kui_worker_join(KuiWorker worker) {
    if (worker == NULL) {
        return;
    }
    SDL_WaitThread(worker->thread, NULL);
    free(worker);
}
