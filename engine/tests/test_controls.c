#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(value) do { if (!(value)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #value); failures++; } } while (0)

static int delayed_wakeup(void *unused) {
    (void)unused;
    SDL_Delay(15);
    SDL_Event event = {0};
    event.type = SDL_EVENT_USER;
    return SDL_PushEvent(&event) ? 0 : 1;
}

static KuiNode scene(KuiApp app, bool inserted, bool disabled) {
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 360);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 240);
    kui_node_color(app, root, KUI_PROP_FILL, 0x101010FF);
    kui_node_color(app, root, KUI_PROP_HOVER_FILL, 0x202020FF);
    if (inserted) {
        KuiNode space = kui_node(app, KUI_SPACER, root, "inserted");
        kui_node_f32(app, space, KUI_PROP_HEIGHT, 4);
    }
    KuiNode button = kui_node(app, KUI_BOX, root, "button");
    kui_node_f32(app, button, KUI_PROP_WIDTH, 100);
    kui_node_f32(app, button, KUI_PROP_HEIGHT, 40);
    kui_node_color(app, button, KUI_PROP_FILL, 0x303030FF);
    kui_node_color(app, button, KUI_PROP_HOVER_FILL, 0x505050FF);
    kui_node_color(app, button, KUI_PROP_ACTIVE_FILL, 0x707070FF);
    kui_node_flag(app, button, KUI_FLAG_DISABLED, disabled);
    kui_node_msg(app, button, 42);
    kui_node_role(app, button, "button");
    KuiNode label = kui_node(app, KUI_TEXT, button, "label");
    kui_node_text(app, label, "Press");
    kui_node_f32(app, label, KUI_PROP_FONT_SIZE, 16);
    KuiNode first = kui_node(app, KUI_PATH, root, "first");
    kui_node_f32(app, first, KUI_PROP_WIDTH, 24);
    kui_node_f32(app, first, KUI_PROP_HEIGHT, 24);
    kui_node_color(app, first, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode second = kui_node(app, KUI_PATH, root, "second");
    kui_node_f32(app, second, KUI_PROP_WIDTH, 24);
    kui_node_f32(app, second, KUI_PROP_HEIGHT, 24);
    kui_node_color(app, second, KUI_PROP_FILL, 0xFFFFFFFF);
    CHECK(kui_node_path_line(app, first, 2, 2, 22, 22, 1));
    CHECK(kui_node_path_line(app, second, 2, 12, 22, 12, 1));
    CHECK(kui_node_path_line(app, first, 2, 22, 22, 2, 1));
    CHECK(!kui_node_path_line(app, first, NAN, 0, 1, 1, 1));
    CHECK(!kui_node_path_line(app, first, 0, 0, 1, 1, 0));
    CHECK(!kui_node_path_line(app, button, 0, 0, 1, 1, 1));
    KuiNode input = kui_node(app, KUI_INPUT, root, "input");
    kui_node_f32(app, input, KUI_PROP_WIDTH, 240);
    kui_node_f32(app, input, KUI_PROP_HEIGHT, 44);
    kui_node_f32(app, input, KUI_PROP_FONT_SIZE, 16);
    kui_node_color(app, input, KUI_PROP_TEXT_COLOR, 0xFFFFFFFF);
    kui_node_label(app, input, "Type here");
    kui_node_flag(app, input, KUI_FLAG_PLACEHOLDER, true);
    kui_node_flag(app, input, KUI_FLAG_NO_FOCUS_RING, true);
    return button;
}

static double fill(KuiAppRec *app, KuiNode node) {
    double x = kui_node_x(app->handle, node), y = kui_node_y(app->handle, node);
    double w = kui_node_w(app->handle, node), h = kui_node_h(app->handle, node);
    double cx = x + w * 0.5, cy = y + h * 0.5;
    double best = -1.0, area = 0.0;
    for (int i = 0; i < app->quad_count; i++) {
        KuiQuad *quad = &app->quads[i];
        if (quad->kind != 0) continue;
        if (cx < quad->x || cy < quad->y || cx > quad->x + quad->w || cy > quad->y + quad->h) continue;
        double candidate = (double)quad->w * (double)quad->h;
        if (best < 0.0 || candidate < area) {
            best = quad->color[0];
            area = candidate;
        }
    }
    return best;
    return -1;
}

static void stroke_scale(int scale) {
    char density[8];
    snprintf(density, sizeof(density), "%d", scale);
    setenv("KUI_SCALE", density, 1);
    KuiApp app = kui_app_create("stroke coverage", 128, 64, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0x000000FF);
    KuiNode path = kui_node(app, KUI_PATH, root, "stroke");
    kui_node_f32(app, path, KUI_PROP_WIDTH, 128);
    kui_node_f32(app, path, KUI_PROP_HEIGHT, 64);
    kui_node_color(app, path, KUI_PROP_FILL, 0xFFFFFFFF);
    CHECK(kui_node_path_line(app, path, 16, 32.25, 112, 32.25, 1));
    kui_frame_end(app);
    SDL_Surface *surface = NULL;
    CHECK(kui_gpu_readback(kui_internal_app(app), &surface));
    CHECK(surface != NULL);
    if (surface) {
        CHECK(surface->w == 128 * scale && surface->h == 64 * scale);
        int partial = 0;
        for (int y = 32 * scale - 10; y <= 32 * scale + 10; y++) {
            // Independent coverage ramp for a straight edge: one physical
            // pixel, regardless of the logical-to-backing scale.
            double distance = fabs((y + 0.5) / scale - 32.25) - 1;
            int expected = (int)lround(255 * fmin(1, fmax(0, 0.5 - distance * scale)));
            Uint8 r, g, b, a;
            CHECK(SDL_ReadSurfacePixel(surface, 64 * scale, y, &r, &g, &b, &a));
            CHECK(abs(r - expected) <= 2 && abs(g - expected) <= 2 && abs(b - expected) <= 2 && a == 255);
            if (r > 0 && r < 255) partial++;
        }
        CHECK(partial > 0 && partial <= 2);
        SDL_DestroySurface(surface);
    }
    kui_app_destroy(app);
    unsetenv("KUI_SCALE");
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create_with_font("controls", 360, 240, KUI_APP_HEADLESS, "assets/fonts/InterVariable.ttf");
    CHECK(app != 0);
    if (app == 0) return 1;
    KuiAppRec *state = kui_internal_app(app);
    CHECK(strstr(state->faces[0]->family_name, "Inter") != NULL);
    kui_frame_begin(app);
    KuiNode button = scene(app, false, false);
    kui_frame_end(app);
    CHECK(state->path_count == 3);
    int strokes = 0;
    for (int i = 0; i < state->quad_count; i++) if (state->quads[i].kind == 7) strokes++;
    CHECK(strokes == 3);
    CHECK(fabs(fill(state, button) - 48.0 / 255) < 0.001);
    KuiNode input = kui_node_find(app, "input");
    CHECK(kui_text_index_at(app, input, 1000, kui_node_y(app, input) + 10) == 0);
    CHECK(kui_text_caret_x(app, input, 0) == kui_node_x(app, input) + 10);

    SDL_Event event = {0};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = 10; event.motion.y = 10; /* inside the label, not just its button */
    kui_platform_map_event(state, &event);
    kui_frame_begin(app); button = scene(app, false, false); kui_frame_end(app);
    CHECK(fabs(fill(state, button) - 80.0 / 255) < 0.001);
    CHECK(fabs(fill(state, kui_node_find(app, "root")) - 32.0 / 255) < 0.001);
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT; event.button.x = 10; event.button.y = 10;
    kui_platform_map_event(state, &event);
    kui_frame_begin(app); button = scene(app, true, false); kui_frame_end(app);
    CHECK(fabs(fill(state, button) - 112.0 / 255) < 0.001);
    CHECK(state->path_count == 3); /* Arena is reset rather than accumulated on rebuild. */
    event.type = SDL_EVENT_MOUSE_BUTTON_UP; event.button.y = 14;
    kui_platform_map_event(state, &event);
    CHECK(kui_event_msg(app) == 42); /* Capture survives insertion/reordering between down/up. */
    kui_frame_begin(app); button = scene(app, false, true); kui_frame_end(app);
    CHECK(fabs(fill(state, button) - 48.0 / 255) < 0.001);

    double before = kui_app_time(app);
    SDL_Delay(3);
    CHECK(kui_app_time(app) > before);
    kui_app_tick(app, 50000);
    CHECK(kui_app_time(app) < before + 1000); /* App clock does not jump with animation ticks. */
    while (kui_event_poll(app, 0)) {}
    SDL_Thread *wake = SDL_CreateThread(delayed_wakeup, "control-wakeup", NULL);
    CHECK(wake != NULL);
    if (wake) {
        before = kui_app_time(app);
        CHECK(kui_event_poll(app, 300));
        double elapsed = kui_app_time(app) - before;
        if (!(elapsed >= 10 && elapsed < 200)) fprintf(stderr, "wakeup elapsed %.2f ms\n", elapsed);
        CHECK(elapsed >= 10 && elapsed < 200); /* Input wakes a wait rather than waiting out a sleep. */
        int status = 1;
        SDL_WaitThread(wake, &status);
        CHECK(status == 0);
    }
    wake = SDL_CreateThread(delayed_wakeup, "long-control-wakeup", NULL);
    CHECK(wake != NULL);
    if (wake) {
        CHECK(kui_event_poll(app, 1e30)); /* A very long finite timeout still wakes safely on an event. */
        int status = 1;
        SDL_WaitThread(wake, &status);
        CHECK(status == 0);
    }
    KuiNode path = kui_node_find(app, "first");
    while (state->path_count < KUI_MAX_PATH_LINES) CHECK(kui_node_path_line(app, path, 2, 2, 4, 4, 1));
    CHECK(!kui_node_path_line(app, path, 2, 2, 4, 4, 1));
    kui_frame_begin(app);
    CHECK(state->path_count == 0);
    kui_frame_end(app);
    kui_app_destroy(app);
    app = kui_app_create("default font", 100, 100, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app != 0) {
        CHECK(strstr(kui_internal_app(app)->faces[0]->family_name, "Inter") != NULL);
        kui_app_destroy(app);
    }
    CHECK(kui_app_create_with_font("bad font", 100, 100, KUI_APP_HEADLESS, "missing-font.ttf") == 0);
    stroke_scale(1);
    stroke_scale(2);
    stroke_scale(3);
    if (failures == 0) puts("control and vector tests passed");
    return failures == 0 ? 0 : 1;
}
