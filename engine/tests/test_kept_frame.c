/* A frame that matches the one on screen is not drawn again. Each step below builds a frame and
 * compares its pixels with the same frame drawn from scratch, so a change that the frame signature
 * misses shows up as stale pixels. KUI_SOFTWARE=1 runs the same steps on the software renderer. */
#include "../src/internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(value) do { if (!(value)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #value); failures++; } } while (0)

static KuiApp app;
static KuiAppRec *state;

typedef struct Scene {
    const char *text;
    uint32_t fill;
    double x, blur, opacity;
    const char *image;
} Scene;

static void frame(Scene s) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 240);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 160);
    kui_node_color(app, root, KUI_PROP_FILL, 0x101418FF);
    KuiNode card = kui_node(app, KUI_BOX, root, "card");
    kui_node_f32(app, card, KUI_PROP_WIDTH, 120);
    kui_node_f32(app, card, KUI_PROP_HEIGHT, 40);
    for (int corner = 0; corner < 4; corner++) kui_node_f32(app, card, KUI_PROP_RADIUS_TL + corner, 12);
    kui_node_f32(app, card, KUI_PROP_TRANSLATE_X, s.x);
    kui_node_f32(app, card, KUI_PROP_OPACITY, s.opacity);
    kui_node_color(app, card, KUI_PROP_FILL, s.fill);
    KuiNode label = kui_node(app, KUI_TEXT, root, "label");
    kui_node_text(app, label, s.text);
    kui_node_f32(app, label, KUI_PROP_FONT_SIZE, 18);
    if (s.image != NULL) {
        KuiNode image = kui_node(app, KUI_IMAGE, root, "image");
        kui_node_image(app, image, s.image, 1);
        kui_node_f32(app, image, KUI_PROP_WIDTH, 60);
        kui_node_f32(app, image, KUI_PROP_HEIGHT, 30);
    }
    if (s.blur > 0) {
        KuiNode glass = kui_node(app, KUI_BOX, root, "glass");
        kui_node_f32(app, glass, KUI_PROP_WIDTH, 200);
        kui_node_f32(app, glass, KUI_PROP_HEIGHT, 50);
        kui_node_f32(app, glass, KUI_PROP_TRANSLATE_Y, -60);
        kui_node_f32(app, glass, KUI_PROP_BACKDROP_BLUR, s.blur);
        kui_node_color(app, glass, KUI_PROP_FILL, 0xFFFFFF20);
    }
    kui_frame_end(app);
}

/* The pixels of the last frame, four bytes each. The caller frees them. */
static unsigned char *pixels(size_t *size) {
    SDL_Surface *surface = NULL;
    bool owned = state->gpu != NULL;
    if (owned) CHECK(kui_gpu_readback(state, &surface));
    else surface = state->soft_target;
    if (surface == NULL) return NULL;
    size_t row = (size_t)surface->w * 4;
    *size = row * (size_t)surface->h;
    unsigned char *copy = malloc(*size);
    for (int y = 0; y < surface->h && copy != NULL; y++)
        memcpy(copy + row * (size_t)y, (unsigned char *)surface->pixels + (size_t)surface->pitch * (size_t)y, row);
    if (owned) SDL_DestroySurface(surface);
    return copy;
}

/* Draws the scene as an app would, then again from scratch, and compares the two. */
static void check(const char *name, Scene s, bool kept) {
    frame(s);
    if (state->frame_kept != kept) {
        fprintf(stderr, "FAIL %s: frame %s\n", name, kept ? "was drawn again" : "was not drawn");
        failures++;
    }
    size_t size = 0, fresh_size = 0;
    unsigned char *shown = pixels(&size);
    state->shown_frame = 0;
    frame(s);
    CHECK(!state->frame_kept);
    unsigned char *fresh = pixels(&fresh_size);
    if (shown == NULL || fresh == NULL || size != fresh_size || memcmp(shown, fresh, size) != 0) {
        fprintf(stderr, "FAIL %s: the window shows stale pixels\n", name);
        failures++;
    }
    free(shown);
    free(fresh);
}

/* The same file name with other pixels, as a cover that finished downloading. */
static void write_image(const char *path, unsigned char red) {
    FILE *file = fopen(path, "wb");
    CHECK(file != NULL);
    if (file == NULL) return;
    fprintf(file, "P6\n8 8\n255\n");
    for (int i = 0; i < 64; i++) fwrite((unsigned char[]){red, 80, 160}, 1, 3, file);
    fclose(file);
}

int main(void) {
    app = kui_app_create_with_font("kept frame", 240, 160, KUI_APP_HEADLESS, "assets/fonts/InterVariable.ttf");
    if (app == 0) return 77;
    state = kui_internal_app(app);
    Scene scene = {.text = "Kept", .fill = 0x3366FFFF, .opacity = 1};
    frame(scene);
    frame(scene);
    check("same frame", scene, true);
    scene.fill = 0x3366FEFF;
    check("one colour step", scene, false);
    check("same colour", scene, true);
    scene.x = 0.25;
    check("quarter pixel move", scene, false);
    scene.opacity = 0.5;
    check("opacity", scene, false);
    scene.text = "New glyphs: Qwxyz &%";
    check("text with new glyphs", scene, false);
    check("same text", scene, true);
    scene.blur = 8;
    check("backdrop blur", scene, false);
    check("same blur", scene, true);
    scene.fill = 0xFF3366FF;
    check("behind the blur", scene, false);

    /* The blur's targets survive skipped frames, then go once the window has settled. */
    if (state->gpu != NULL) {
        for (int i = 0; i < 10; i++) frame(scene);
        CHECK(state->frame_kept);
        CHECK(state->backdrop_scene != NULL);
        for (int i = 0; i < 130; i++) frame(scene);
        CHECK(state->backdrop_scene == NULL);
        check("after releasing the blur targets", scene, true);
        CHECK(state->backdrop_scene != NULL);
    }
    scene.blur = 0;
    check("blur removed", scene, false);

    char path[64];
    snprintf(path, sizeof(path), "kept-frame-%llu.ppm", (unsigned long long)SDL_GetPerformanceCounter());
    write_image(path, 20);
    scene.image = path;
    check("image", scene, false);
    check("same image", scene, true);
    write_image(path, 230);
    kui_image_invalidate(state, path);
    check("image file with new pixels", scene, false);

    /* A lookup table writes into the texture it already has, so no quad changes. */
    static double table[768];
    for (int i = 0; i < 768; i++) table[i] = i % 256;
    CHECK(kui_image_lookup_source(app, 0, path));
    CHECK(kui_image_lookup(app, 0, table, 768));
    scene.image = "lut:0";
    check("lookup image", scene, false);
    for (int i = 0; i < 768; i++) table[i] = 255 - i % 256;
    CHECK(kui_image_lookup(app, 0, table, 768));
    check("lookup image with new values", scene, false);
    remove(path);
    kui_app_destroy(app);
    return failures == 0 ? 0 : 1;
}
