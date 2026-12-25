/* A large picture decodes on a thread. The window draws on meanwhile, shows the picture at another
 * size where it has one, and ends with the same pixels as a run that waits for the file. */
#include "../src/internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(value) do { if (!(value)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #value); failures++; } } while (0)

static KuiApp app;
static KuiAppRec *state;

/* One picture as wide as asked; NULL leaves it out. */
static void frame(const char *path, double width) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 240);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 160);
    kui_node_color(app, root, KUI_PROP_FILL, 0x101418FF);
    if (path != NULL) {
        KuiNode image = kui_node(app, KUI_IMAGE, root, "image");
        kui_node_image(app, image, path, 1);
        kui_node_color(app, image, KUI_PROP_TEXT_COLOR, 0xFFFFFFFF); /* no tint */
        kui_node_f32(app, image, KUI_PROP_WIDTH, width);
        kui_node_f32(app, image, KUI_PROP_HEIGHT, width / 2);
    }
    kui_frame_end(app);
}

/* The colour in the middle of the picture, as 0xRRGGBB. */
static unsigned middle(double width) {
    SDL_Surface *surface = NULL;
    bool owned = state->gpu != NULL;
    if (owned) CHECK(kui_gpu_readback(state, &surface));
    else surface = state->soft_target;
    if (surface == NULL) return 0;
    double scale = surface->w / 240.0;
    Uint8 r = 0, g = 0, b = 0, a = 0;
    SDL_ReadSurfacePixel(surface, (int)(width / 2 * scale), (int)(width / 4 * scale), &r, &g, &b, &a);
    if (owned) SDL_DestroySurface(surface);
    return (unsigned)r << 16 | (unsigned)g << 8 | b;
}

static bool close_to(unsigned color, unsigned wanted) {
    for (int shift = 0; shift < 24; shift += 8)
        if (abs((int)(color >> shift & 255) - (int)(wanted >> shift & 255)) > 2) return false;
    return true;
}

static void write_image(const char *path, int width, int height, unsigned char red) {
    SDL_Surface *surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGB24);
    CHECK(surface != NULL);
    if (surface == NULL) return;
    SDL_FillSurfaceRect(surface, NULL, SDL_MapSurfaceRGB(surface, red, 80, 160));
    CHECK(SDL_SaveBMP(surface, path));
    SDL_DestroySurface(surface);
}

/* Draws until the picture has the colour. Counts the frames that did not have it. */
static int wait_for(const char *path, double width, unsigned color) {
    for (int waited = 0; waited < 500; waited++) {
        frame(path, width);
        if (close_to(middle(width), color)) return waited;
        SDL_Delay(5);
    }
    fprintf(stderr, "FAIL: the picture never came, the middle is %06x\n", middle(width));
    failures++;
    return -1;
}

int main(void) {
    SDL_setenv_unsafe("KUI_IMAGE_BACKGROUND", "1", 1);
    app = kui_app_create_with_font("image loader", 240, 160, KUI_APP_HEADLESS, "assets/fonts/InterVariable.ttf");
    if (app == 0) return 77;
    state = kui_internal_app(app);
    char large[64], small[64];
    unsigned long long stamp = SDL_GetPerformanceCounter();
    snprintf(large, sizeof(large), "loader-large-%llu.bmp", stamp);
    snprintf(small, sizeof(small), "loader-small-%llu.bmp", stamp);
    write_image(large, 2400, 1200, 20);
    write_image(small, 64, 32, 200);

    frame(small, 100);
    CHECK(close_to(middle(100), 0xC850A0));
    CHECK(state->image_loader == NULL);

    /* Until the picture is there the page shows, never the grey box of a missing file. */
    for (int i = 0; i < 20; i++) {
        frame(large, 100);
        unsigned shown = middle(100);
        CHECK(close_to(shown, 0x101418) || close_to(shown, 0x1450A0));
    }
    wait_for(large, 100, 0x1450A0);

    /* At a new size the old one stands in: no frame is empty. */
    CHECK(wait_for(large, 60, 0x1450A0) == 0);
    CHECK(wait_for(large, 200, 0x1450A0) == 0);

    /* A new file under the same name. */
    write_image(large, 2400, 1200, 230);
    kui_image_invalidate(state, large);
    wait_for(large, 100, 0xE650A0);

    /* A request that scrolls away leaves nothing behind, and may come back. */
    kui_image_invalidate(state, large);
    frame(large, 100);
    for (int i = 0; i < 5; i++) frame(NULL, 0);
    SDL_Delay(100);
    for (int i = 0; i < 5; i++) frame(NULL, 0);
    wait_for(large, 100, 0xE650A0);

    /* A file that no decoder reads ends in the grey box, and the app goes on. */
    FILE *cut = fopen(large, "wb");
    if (cut != NULL) {
        fprintf(cut, "P6\n2400 1200\n255\nnot enough");
        fclose(cut);
    }
    kui_image_invalidate(state, large);
    bool boxed = false;
    for (int i = 0; i < 500 && !boxed; i++) {
        frame(large, 100);
        boxed = !close_to(middle(100), 0x101418);
        SDL_Delay(5);
    }
    CHECK(boxed);

    /* An app that closes in the middle of a decode. */
    write_image(large, 2400, 1200, 90);
    kui_image_invalidate(state, large);
    frame(large, 100);
    kui_app_destroy(app);
    remove(large);
    remove(small);
    if (failures == 0) printf("image loader ok\n");
    return failures == 0 ? 0 : 1;
}
