#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define chdir _chdir
#define getcwd _getcwd
#else
#include <unistd.h>
#endif

/* Image paths are relative. They resolve from the working directory first and
 * then from the executable's folder, so an app started from anywhere (a bundle
 * opened from Finder, for example) still finds its own images. An image whose
 * file is missing paints the placeholder, and shows once the file exists: the
 * failure is retried. The test runs from / so only the executable's folder can
 * satisfy the relative names. */

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void place(KuiApp app, KuiNode parent, const char *key, double x, const char *path) {
    KuiNode node = kui_node(app, KUI_IMAGE, parent, key);
    kui_node_i32(app, node, KUI_PROP_POSITION, 1);
    kui_node_f32(app, node, KUI_PROP_LEFT, x);
    kui_node_f32(app, node, KUI_PROP_TOP, 0);
    kui_node_f32(app, node, KUI_PROP_WIDTH, 60);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, 40);
    kui_node_image(app, node, path, 2);
}

/* Draws the three images side by side and reads the centre pixel of each. */
static void render(KuiApp app, const char *png, const char *svg, const char *late, Uint8 px[3][3]) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 240);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 40);
    kui_node_color(app, root, KUI_PROP_FILL, 0x000000FF);
    place(app, root, "png", 0, png);
    place(app, root, "svg", 80, svg);
    place(app, root, "late", 160, late);
    kui_frame_end(app);

    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-image-assets-%llu.png",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        for (int i = 0; i < 3; i++) {
            Uint8 a = 0;
            CHECK(SDL_ReadSurfacePixel(surface, 30 + 80 * i, 20, &px[i][0], &px[i][1], &px[i][2], &a));
        }
        SDL_DestroySurface(surface);
    }
    remove(path);
}

static void write_green_png(const char *path) {
    SDL_Surface *green = SDL_CreateSurface(40, 30, SDL_PIXELFORMAT_RGBA8888);
    CHECK(green != NULL);
    if (green) {
        SDL_FillSurfaceRect(green, NULL, SDL_MapRGB(SDL_GetPixelFormatDetails(green->format),
                                                   SDL_GetSurfacePalette(green), 0, 255, 0));
        CHECK(SDL_SavePNG(green, path));
        SDL_DestroySurface(green);
    }
}

static void write_green_svg(const char *path) {
    FILE *file = fopen(path, "w");
    CHECK(file != NULL);
    if (file) {
        fputs("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"20\" height=\"20\">"
              "<rect width=\"20\" height=\"20\" fill=\"#00ff00\"/></svg>\n", file);
        fclose(file);
    }
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("image assets", 240, 40, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;

    const char *dir = SDL_GetBasePath();
    CHECK(dir != NULL);
    char png_file[1024], svg_file[1024], late_file[1024];
    snprintf(png_file, sizeof(png_file), "%skui-image-assets-probe.png", dir);
    snprintf(svg_file, sizeof(svg_file), "%skui-image-assets-probe.svg", dir);
    snprintf(late_file, sizeof(late_file), "%skui-image-assets-late.png", dir);
    write_green_png(png_file);
    write_green_svg(svg_file);
    remove(late_file);

    char cwd[1024];
    CHECK(getcwd(cwd, sizeof(cwd)) != NULL);
    CHECK(chdir("/") == 0);

    Uint8 px[3][3] = {{0}};
    render(app, "kui-image-assets-probe.png", "kui-image-assets-probe.svg", "kui-image-assets-late.png", px);
    CHECK(px[0][1] > 200 && px[0][0] < 60); /* PNG found beside the executable */
    CHECK(px[1][1] > 200 && px[1][0] < 60); /* SVG found beside the executable */
    CHECK(px[2][1] < 120);                  /* missing: the placeholder, not green */

    /* The missing file appears; a later frame, past the retry interval, shows it. */
    write_green_png(late_file);
    SDL_Delay(1100);
    render(app, "kui-image-assets-probe.png", "kui-image-assets-probe.svg", "kui-image-assets-late.png", px);
    CHECK(px[2][1] > 200 && px[2][0] < 60);

    remove(png_file);
    remove(svg_file);
    remove(late_file);
    CHECK(chdir(cwd) == 0);
    kui_app_destroy(app);
    if (failures == 0) printf("image assets: ok\n");
    return failures == 0 ? 0 : 1;
}
