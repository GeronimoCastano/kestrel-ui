#include "internal.h"
#include "kui/kui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return (x > y) - (x < y);
}

static void set_color(KuiQuad *quad, unsigned int index) {
    quad->color[0] = (float)(index & 255u) / 255.0f;
    quad->color[1] = (float)((index >> 8) & 255u) / 255.0f;
    quad->color[2] = (float)((index >> 16) & 255u) / 255.0f;
    quad->color[3] = 1.0f;
}

int main(int argc, char **argv) {
    int instances = argc > 1 ? atoi(argv[1]) : 10000;
    int frames = argc > 2 ? atoi(argv[2]) : 180;
    /* "clipped" puts each row of quads under its own two-deep rounded
     * overflow clip, so every row is a batch with a clip chain. */
    int clipped = argc > 3 && strcmp(argv[3], "clipped") == 0;
    if (instances < 1 || instances > 10000 || frames < 10) {
        return 1;
    }
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("quad perf", 1280, 800, KUI_APP_HEADLESS);
    KuiAppRec *record = kui_internal_app(app);
    if (app == 0 || record == NULL) {
        fprintf(stderr, "perf: app failed\n");
        return 1;
    }
    KuiQuad *quads = calloc((size_t)instances, sizeof(KuiQuad));
    double *samples = calloc((size_t)frames, sizeof(double));
    if (quads == NULL || samples == NULL) {
        return 1;
    }
    const int columns = 100;
    int rows = (instances + columns - 1) / columns;
    if (clipped) {
        record->clip_chains = calloc((size_t)rows + 1, sizeof(KuiClipChain));
        if (record->clip_chains == NULL) return 1;
        record->clip_chain_capacity = rows + 1;
        record->clip_chain_count = rows + 1;
        for (int row = 0; row < rows; row++) {
            KuiClipChain *chain = &record->clip_chains[row + 1];
            float top = (float)(20 + row * 7) - 0.5f;
            float outer[4] = {10.0f, top - 2.0f, 1220.0f, top + 9.0f};
            float inner[4] = {14.0f, top, 1216.0f, top + 7.0f};
            for (int i = 0; i < 4; i++) {
                chain->rect[0][i] = outer[i];
                chain->rect[1][i] = inner[i];
                chain->radii[0][i] = 5.0f;
                chain->radii[1][i] = 3.0f;
            }
            for (int level = 0; level < 2; level++) chain->xform[level][0] = 1.0f;
            chain->count[0] = 2.0f;
        }
    }
    for (int i = 0; i < instances; i++) {
        int column = i % columns;
        int row = i / columns;
        KuiQuad *quad = &quads[i];
        quad->x = (float)(20 + column * 12);
        quad->y = (float)(20 + row * 7);
        quad->w = 8.0f;
        quad->h = 6.0f;
        quad->kind = 0;
        quad->texture = NULL;
        quad->clip[0] = 0.0f;
        quad->clip[1] = 0.0f;
        quad->clip[2] = 1280.0f;
        quad->clip[3] = 800.0f;
        set_color(quad, (unsigned int)i);
        if (clipped) {
            quad->clip_chain = row + 1;
            quad->clip[1] = quad->y - 3.0f;
            quad->clip[3] = quad->y + 10.0f;
        }
    }

    int draw_calls = 0;
    int submitted = 0;
    for (int frame = 0; frame < 10; frame++) {
        SDL_GPUCommandBuffer *command = NULL;
        if (!kui_gpu_begin(record, &command)) {
            fprintf(stderr, "perf: command buffer failed\n");
            return 1;
        }
        kui_gpu_draw(record, command, quads, instances);
        kui_gpu_wait(app);
    }
    unsigned long long allocations_at_warmup = kui_render_allocations(app);
    for (int frame = 0; frame < frames; frame++) {
        double start = now_ms();
        SDL_GPUCommandBuffer *command = NULL;
        if (!kui_gpu_begin(record, &command)) {
            fprintf(stderr, "perf: command buffer failed\n");
            return 1;
        }
        kui_gpu_draw(record, command, quads, instances);
        kui_gpu_wait(app);
        samples[frame] = now_ms() - start;
        draw_calls = kui_draw_call_count(app);
        submitted = record->submitted_instances;
        if (submitted != instances) {
            fprintf(stderr, "perf: submitted %d of %d instances\n", submitted, instances);
            return 1;
        }
    }
    int verified = 1;
    SDL_Surface *surface = NULL;
    if (!kui_gpu_readback(record, &surface) || surface == NULL) {
        fprintf(stderr, "perf: readback failed\n");
        return 1;
    }
    int checks[3] = {0, instances / 2, instances - 1};
    for (int c = 0; c < 3; c++) {
        int index = checks[c];
        int column = index % columns;
        int row = index / columns;
        Uint8 r = 0, g = 0, b = 0, a = 0;
        if (!SDL_ReadSurfacePixel(surface, 20 + column * 12 + 4, 20 + row * 7 + 3, &r, &g, &b, &a)) {
            verified = 0;
            break;
        }
        int expected[3] = {index & 255, (index >> 8) & 255, (index >> 16) & 255};
        int actual[3] = {r, g, b};
        for (int channel = 0; channel < 3; channel++) {
            if (abs(actual[channel] - expected[channel]) > 3) verified = 0;
        }
        if (a < 250) verified = 0;
    }
    SDL_DestroySurface(surface);
    qsort(samples, (size_t)frames, sizeof(double), compare_double);
    double p50 = samples[frames / 2];
    double p95 = samples[(int)((double)frames * 0.95)];
    double p99 = samples[(int)((double)frames * 0.99)];
    double total = 0.0;
    for (int i = 0; i < frames; i++) total += samples[i];
    printf("{\n");
    printf("  \"benchmark\": \"%s\",\n", clipped ? "gpu-rounded-clip-batch" : "gpu-instance-batch");
    printf("  \"quads\": %d,\n", instances);
    printf("  \"requested_instances\": %d,\n", instances);
    printf("  \"submitted_instances\": %d,\n", submitted);
    printf("  \"readback_verified\": %s,\n", verified ? "true" : "false");
    printf("  \"frames\": %d,\n", frames);
    printf("  \"draw_calls\": %d,\n", draw_calls);
    printf("  \"render_allocations_total\": %llu,\n", (unsigned long long)kui_render_allocations(app));
    printf("  \"steady_state_allocations\": %llu,\n",
           (unsigned long long)kui_render_allocations(app) - allocations_at_warmup);
    printf("  \"frame_ms_p50\": %.3f,\n", p50);
    printf("  \"frame_ms_p95\": %.3f,\n", p95);
    printf("  \"frame_ms_p99\": %.3f,\n", p99);
    printf("  \"frame_ms_mean\": %.3f,\n", total / (double)frames);
    printf("  \"fps_p50\": %.1f\n", 1000.0 / p50);
    printf("}\n");
    free(samples);
    free(quads);
    kui_app_destroy(app);
    return verified && draw_calls == (clipped ? rows : 1) ? 0 : 1;
}
