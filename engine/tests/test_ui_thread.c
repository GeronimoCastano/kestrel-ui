#include "kui/kui.h"
#include "kui/kui_worker.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

typedef struct Work {
    KuiApp app;
    volatile int done;
} Work;

static void compute(void *user) {
    Work *work = user;
    unsigned long long total = 0;
    for (unsigned long long i = 0; i < 200000000ull; i++) total += i;
    kui_app_post(work->app, 42, (void *)(long)(total % 97 + 1));
    work->done = 1;
}

static void scene(KuiApp app) {
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 640);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 480);
    for (int i = 0; i < 120; i++) {
        KuiNode label = kui_node(app, KUI_TEXT, root, "line");
        kui_node_text(app, label, "The quick brown fox jumps over the lazy dog");
        kui_node_f32(app, label, KUI_PROP_FONT_SIZE, 14);
    }
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("ui-thread", 640, 480, KUI_APP_HEADLESS);
    Work work = {.app = app, .done = 0};
    if (app == 0) return 1;
    /* Warm the text/layout caches before measuring worker interference. */
    for (int i = 0; i < 3; i++) {
        kui_frame_begin(app);
        scene(app);
        kui_frame_end(app);
    }
    KuiWorker worker = kui_worker_start(compute, &work);
    if (worker == NULL) return 1;
    double worst_ms = 0.0;
    double samples[512];
    int sample_count = 0;
    int messages = 0;
    while (!work.done) {
        Uint64 start = SDL_GetPerformanceCounter();
        kui_frame_begin(app);
        scene(app);
        kui_frame_end(app);
        double elapsed = (double)(SDL_GetPerformanceCounter() - start) * 1000.0 /
                         (double)SDL_GetPerformanceFrequency();
        if (elapsed > worst_ms) worst_ms = elapsed;
        if (sample_count < 512) samples[sample_count++] = elapsed;
        while (kui_event_poll(app, 0.0)) {
            if (kui_event_is(app, KUI_EVENT_WORKER) && kui_event_msg(app) == 42 &&
                kui_event_data(app) != NULL) messages++;
        }
    }
    kui_worker_join(worker);
    while (kui_event_poll(app, 1.0)) {
        if (kui_event_is(app, KUI_EVENT_WORKER) && kui_event_msg(app) == 42 &&
            kui_event_data(app) != NULL) messages++;
    }
    remove("/tmp/kui-ui-thread.db");
    KuiDb db = kui_db_open("/tmp/kui-ui-thread.db");
    if (db != 0) kui_db_exec(db, "CREATE TABLE kv(key TEXT PRIMARY KEY, value TEXT)");
    Uint64 db_start = SDL_GetPerformanceCounter();
    int db_ok = db != 0 && kui_db_put_int(db, "frame", 7) == 0 &&
                kui_db_get_int(db, "frame", -1) == 7;
    double db_ms = (double)(SDL_GetPerformanceCounter() - db_start) * 1000.0 /
                   (double)SDL_GetPerformanceFrequency();
    if (db != 0) kui_db_close(db);
    kui_app_destroy(app);
    if (!work.done || messages != 1) {
        fprintf(stderr, "worker did not finish or post\n");
        return 1;
    }
    if (!db_ok || db_ms > 50.0) {
        fprintf(stderr, "database path blocked the UI thread: %.2f ms\n", db_ms);
        return 1;
    }
    for (int i = 0; i < sample_count; i++) {
        for (int j = i + 1; j < sample_count; j++) {
            if (samples[j] < samples[i]) {
                double swap = samples[i]; samples[i] = samples[j]; samples[j] = swap;
            }
        }
    }
    double p95 = sample_count > 0 ? samples[(sample_count * 95) / 100] : worst_ms;
    if (p95 > 16.0) {
        fprintf(stderr, "UI frame p95 blocked while worker ran: %.2f ms (worst %.2f)\n", p95, worst_ms);
        return 1;
    }
    printf("ui thread tests passed (p95 %.2f ms, worst %.2f ms, db %.2f ms)\n", p95, worst_ms, db_ms);
    return 0;
}
