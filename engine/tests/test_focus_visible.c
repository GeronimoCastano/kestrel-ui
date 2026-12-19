/* :focus-visible. Keyboard focus, and focus on a text field, shows the visible focus fill. A pointer
 * press on another control shows only the plain focus fill, and a modifier key alone is not keyboard
 * use. Each check reads the colour a box shows in a snapshot, so the render path is covered too. */
#include "kui/kui.h"
#include "../src/internal.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

#define RED 0xFF0000FFu
#define GREEN 0x00FF00FFu
#define BLUE 0x0000FFFFu

static void place(KuiApp app, KuiNode node, double top) {
    kui_node_i32(app, node, KUI_PROP_POSITION, 1);
    kui_node_f32(app, node, KUI_PROP_LEFT, 0.0);
    kui_node_f32(app, node, KUI_PROP_TOP, top);
    kui_node_f32(app, node, KUI_PROP_WIDTH, 40.0);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, 20.0);
}

/* Three controls at 0, 20 and 40 px. The first has a visible focus fill, the second only the plain
 * one, and the field a visible one. Rebuilt each frame with the same keys, so focus carries over. */
static void build(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode first = kui_node(app, KUI_BUTTON, root, "first");
    place(app, first, 0.0);
    kui_node_color(app, first, KUI_PROP_FILL, RED);
    kui_node_color(app, first, KUI_PROP_FOCUS_FILL, GREEN);
    kui_node_color(app, first, KUI_PROP_FOCUS_VISIBLE_FILL, BLUE);
    KuiNode second = kui_node(app, KUI_BUTTON, root, "second");
    place(app, second, 20.0);
    kui_node_color(app, second, KUI_PROP_FILL, RED);
    kui_node_color(app, second, KUI_PROP_FOCUS_FILL, GREEN);
    KuiNode field = kui_node(app, KUI_INPUT, root, "field");
    place(app, field, 40.0);
    kui_node_color(app, field, KUI_PROP_FILL, RED);
    kui_node_color(app, field, KUI_PROP_FOCUS_FILL, GREEN);
    kui_node_color(app, field, KUI_PROP_FOCUS_VISIBLE_FILL, BLUE);
    kui_frame_end(app);
}

static void expect_fill(KuiApp app, const char *name, int x, int y, uint32_t want) {
    char path[512];
    snprintf(path, sizeof(path), "%s/kui-focus-visible.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface != NULL) {
        Uint8 r = 0, g = 0, b = 0, a = 0;
        CHECK(SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a));
        unsigned got_r = r, got_g = g, got_b = b;
        unsigned want_r = want >> 24, want_g = (want >> 16) & 0xFFu, want_b = (want >> 8) & 0xFFu;
        if (got_r != want_r || got_g != want_g || got_b != want_b) {
            fprintf(stderr, "FAIL %s: pixel %d,%d is %u,%u,%u, want %u,%u,%u\n", name, x, y,
                    got_r, got_g, got_b, want_r, want_g, want_b);
            failures++;
        }
        SDL_DestroySurface(surface);
    }
    remove(path);
}

static void key(KuiAppRec *app, SDL_Keycode code, SDL_Keymod mods) {
    SDL_Event event = {0};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = code;
    event.key.mod = mods;
    kui_platform_map_event(app, &event);
}

static void click(KuiAppRec *app, float x, float y) {
    SDL_Event event = {0};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
    kui_platform_map_event(app, &event);
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    kui_platform_map_event(app, &event);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("focus visible", 64, 64, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;
    KuiAppRec *record = kui_internal_app(app);
    build(app);
    expect_fill(app, "no focus shows the base fill", 20, 10, RED);

    key(record, SDLK_TAB, SDL_KMOD_NONE);
    build(app);
    expect_fill(app, "keyboard focus shows the visible fill", 20, 10, BLUE);
    expect_fill(app, "an unfocused control keeps its base fill", 20, 30, RED);

    key(record, SDLK_TAB, SDL_KMOD_NONE);
    build(app);
    expect_fill(app, "keyboard focus without a visible fill shows the plain one", 20, 30, GREEN);

    click(record, 20.0f, 10.0f);
    build(app);
    expect_fill(app, "pointer focus shows only the plain fill", 20, 10, GREEN);

    key(record, SDLK_LSHIFT, SDL_KMOD_LSHIFT);
    build(app);
    expect_fill(app, "a modifier key alone keeps pointer focus", 20, 10, GREEN);

    click(record, 20.0f, 50.0f);
    build(app);
    expect_fill(app, "a text field shows the visible fill under pointer focus", 20, 50, BLUE);

    key(record, SDLK_TAB, SDL_KMOD_NONE);
    build(app);
    expect_fill(app, "keyboard focus wraps to the first control", 20, 10, BLUE);

    kui_app_destroy(app);
    if (failures) {
        fprintf(stderr, "%d focus-visible checks failed\n", failures);
        return 1;
    }
    puts("focus-visible tests passed");
    return 0;
}
