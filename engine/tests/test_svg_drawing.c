#include "drawing_check.h"

#define SVG "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 100 100'>"

static KuiNode art(KuiApp app, KuiNode root, const char *key, const char *markup, double x, double y, double size) {
    KuiNode node = at(app, KUI_IMAGE, root, key, x, y, size, size);
    kui_node_svg(app, node, markup, 0);
    kui_node_color(app, node, KUI_PROP_TEXT_COLOR, 0xFFFFFFFF); /* a picture's tint */
    return node;
}

/* Draws one 100 by 100 document at its own size. */
static SDL_Surface *drawn(const char *markup) {
    KuiApp app = kui_app_create("svg", 100, 100, KUI_APP_HEADLESS);
    art(app, page(app, 100, 100), "art", markup, 0, 0, 100);
    kui_frame_end(app);
    SDL_Surface *s = seen(app);
    kui_app_destroy(app);
    return s;
}

static double red_ink(const char *markup) { /* how much a black drawing covers */
    SDL_Surface *s = drawn(markup);
    double sum = ink(s, 0, 0, 0, 100, 100);
    SDL_DestroySurface(s);
    return sum;
}

static void parsing(void) {
    /* An arc a hair short of a full turn is a whole circle, not a sliver. */
    NEAR(red_ink(SVG "<path d='M50 10A40 40 0 1 1 49.99 10Z'/></svg>"), M_PI * 1600, 20);
    NEAR(red_ink(SVG "<path d='M50 10A40 40 0 1 1 49.9999 10Z'/></svg>"), M_PI * 1600, 20);
    /* A clip named by a group stays with the group while a child moves. */
    NEAR(red_ink(SVG "<clipPath id='c'><rect x='10' y='10' width='40' height='40'/></clipPath>"
                 "<g clip-path='url(#c)'><rect width='100' height='100' transform='translate(30 30)'/></g></svg>"), 400, 2);
    /* A clip on the element itself moves with it. */
    NEAR(red_ink(SVG "<clipPath id='c'><rect x='10' y='10' width='40' height='40'/></clipPath>"
                 "<rect width='100' height='100' transform='translate(30 30)' clip-path='url(#c)'/></svg>"), 1600, 2);
    /* A mask lets half the black through where it is mid grey, and nothing where it is black. */
    NEAR(red_ink(SVG "<mask id='m'><rect width='100' height='50' fill='#808080'/><rect y='50' width='50' height='50'"
                 " fill='#fff'/></mask><rect width='100' height='100' mask='url(#m)'/></svg>"), 5000 * 128 / 255.0 + 2500, 12);
    NEAR(red_ink(SVG "<mask id='m'><rect width='20' height='20' fill='#fff'/></mask>"
                 "<g transform='translate(50 50) scale(2)' mask='url(#m)'><rect width='50' height='50'/></g></svg>"), 1600, 2);
    NEAR(red_ink(SVG "<mask id='m'/><rect width='100' height='100' mask='url(#m)'/></svg>"), 0, 0.1);
    NEAR(red_ink(SVG "<rect width='10' height='100' mask='url(#none)'/></svg>"), 1000, 1);
    /* A gradient across the shape's box, written as fractions and as percentages. */
    SDL_Surface *fraction = drawn(SVG "<linearGradient id='g' x2='1'><stop offset='0' stop-color='#fff'/><stop offset='1'/>"
                                  "</linearGradient><rect width='100' height='100' fill='url(#g)'/></svg>");
    NEAR(channel(fraction, 50, 50, 0), 127, 4);
    NEAR(channel(fraction, 95, 50, 0), 12, 5);
    SDL_Surface *percent = drawn(SVG "<linearGradient id='g' x2='100%'><stop offset='0' stop-color='#fff'/>"
                                 "<stop offset='1'/></linearGradient><rect width='100' height='100' fill='url(#g)'/></svg>");
    for (int x = 0; x < 100; x += 7) CHECK(channel(fraction, x, 50, 0) == channel(percent, x, 50, 0));
    SDL_DestroySurface(percent);
    SDL_DestroySurface(fraction);
}

/* The first and last column with ink. */
static void extent(SDL_Surface *s, int y0, int y1, int *left, int *right) {
    *left = 1000, *right = -1;
    for (int y = y0; y < y1; y++) for (int x = 0; s && x < s->w; x++)
        if (channel(s, x, y, 0) < 128) *left = x < *left ? x : *left, *right = x > *right ? x : *right;
}

static void text(void) {
    int left, right;
    SDL_Surface *s = drawn(SVG "<text x='50' y='30' font-size='20' text-anchor='middle'>HIH</text>"
                           "<text x='10' y='60' font-size='14' textLength='80'>H I H</text>"
                           "<text x='90' y='90' font-size='20' text-anchor='end'>H<tspan fill='#f00'>H</tspan></text></svg>");
    extent(s, 10, 35, &left, &right);
    CHECK(right - left > 25);
    NEAR((left + right) / 2.0, 50, 1.5);
    extent(s, 45, 65, &left, &right);
    NEAR(left, 11, 1.5);
    NEAR(right, 89, 1.5);
    /* The second letter is red, so only the first one shows in the red channel. */
    extent(s, 72, 95, &left, &right);
    CHECK(right > 65 && right < 78);
    double red = 0;
    for (int x = 78; x < 90; x++) red += channel(s, x, 84, 0) > 200 && channel(s, x, 84, 1) < 60;
    CHECK(red > 1);
    SDL_DestroySurface(s);
    NEAR(red_ink(SVG "<text x='10' y='50' font-size='40' display='none'>H</text></svg>"), 0, 0.1);
    NEAR(red_ink(SVG "<text x='10' y='50' font-size='40'> \n </text></svg>"), 0, 0.1);
    double one = red_ink(SVG "<text x='10' y='50' font-size='40'>&amp;</text></svg>");
    CHECK(one > 50);
    NEAR(red_ink(SVG "<text x='10' y='50' font-size='40'>&#38;</text></svg>"), one, 0.01);
    /* Scaled up from a tiny unit, the letters keep their shape. */
    NEAR(red_ink(SVG "<text transform='translate(10 50) scale(40)' font-size='1'>&amp;</text></svg>"), one, one * 0.03);
    /* Stray tags do no harm. */
    CHECK(red_ink(SVG "</tspan><text x='10' y='50' font-size='40'>H</text></text></g></svg>") > 50);
}

static void files(void) {
    char path[512];
    snprintf(path, sizeof(path), "%s/kui-clip.svg", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    const char *markup = SVG "<clipPath id='c'><rect width='50' height='50'/></clipPath>"
                             "<rect width='100' height='100' clip-path='url(#c)'/></svg>";
    CHECK(SDL_SaveFile(path, markup, strlen(markup)));
    KuiApp app = kui_app_create("svg", 100, 100, KUI_APP_HEADLESS);
    kui_node_image(app, at(app, KUI_IMAGE, page(app, 100, 100), "art", 0, 0, 100, 100), path, 0);
    kui_frame_end(app);
    SDL_Surface *s = seen(app);
    NEAR(ink(s, 0, 0, 0, 100, 100), 2500, 2);
    SDL_DestroySurface(s);
    kui_app_destroy(app);
    remove(path);
}

static void caches(void) {
    KuiApp handle = kui_app_create("svg", 400, 100, KUI_APP_HEADLESS);
    KuiAppRec *app = kui_internal_app(handle);
    /* Many dash offsets of one drawing in one frame. */
    for (int frame = 0; frame < 3; frame++) {
        KuiNode root = page(handle, 400, 100);
        for (int i = 0; i < 20; i++) {
            char key[16];
            snprintf(key, sizeof(key), "dash%d", i);
            KuiNode node = art(handle, root, key, SVG "<path d='M0 50H100' stroke='#000' stroke-width='20'/></svg>",
                               i * 20, 0, 20);
            kui_node_f32(handle, node, KUI_PROP_SVG_DASH_BASE, 100);
            kui_node_i32(handle, node, KUI_PROP_SVG_DASH_COUNT, 1);
            kui_node_f32(handle, node, KUI_PROP_SVG_DASH_OFFSET, i * 5.0 + frame);
        }
        kui_frame_end(handle);
        SDL_Surface *s = seen(handle);
        NEAR(ink(s, 0, 0, 0, 20, 20), 20 * 4 * (1 - frame / 100.0), 3);
        NEAR(ink(s, 0, 380, 0, 400, 20), 20 * 4 * (1 - (95 + frame) / 100.0), 3);
        SDL_DestroySurface(s);
    }
    /* Thirty drawings, one of them new each frame: only that one is rasterised. */
    unsigned long long before = 0;
    for (int frame = 0; frame < 8; frame++) {
        KuiNode root = page(handle, 400, 100);
        for (int i = 0; i < 30; i++) {
            char key[16], markup[256];
            snprintf(key, sizeof(key), "still%d", i);
            snprintf(markup, sizeof(markup), SVG "<circle cx='50' cy='50' r='%d'/></svg>", i == 7 ? 60 + frame : 10 + i);
            art(handle, root, key, markup, i % 20 * 20, i / 20 * 20, 20);
        }
        kui_frame_end(handle);
        SDL_DestroySurface(seen(handle));
        if (frame == 1) before = app->svg_rasters;
    }
    CHECK(app->svg_rasters - before <= 6 * 2); /* a snapshot may draw the frame again */
    /* Pictures of the last second stay past the budget, except when the app asks for all the room. */
    int kept = app->image_count;
    if (app->gpu != NULL) {
        app->frame++;
        kui_image_trim(app, 1);
        CHECK(app->image_count == kept);
        kui_image_trim(app, 0);
        CHECK(app->image_count < kept);
    }
    kui_app_destroy(handle);
}

/* A drawing in an enlarged box is rasterised at the size it is shown, so its edge stays sharp. */
static void scaled(void) {
    KuiApp app = kui_app_create("svg", 200, 200, KUI_APP_HEADLESS);
    for (int frame = 0; frame < 3; frame++) {
        KuiNode box = at(app, KUI_BOX, page(app, 200, 200), "box", 75, 75, 50, 50);
        kui_node_f32(app, box, KUI_PROP_SCALE, 4);
        art(app, box, "art", SVG "<rect width='50' height='100'/></svg>", 0, 0, 50);
        kui_frame_end(app);
        SDL_DestroySurface(seen(app));
    }
    SDL_Surface *s = seen(app);
    int soft = 0;
    for (int x = 0; x < 200; x++) soft += channel(s, x, 100, 0) > 10 && channel(s, x, 100, 0) < 245;
    CHECK(soft <= 1);
    NEAR(ink(s, 0, 0, 0, 200, 200), 100 * 200, 210);
    SDL_DestroySurface(s);
    kui_app_destroy(app);
}

/* A first frame whose text fills the atlas is drawn, and the call returns. */
static void large_first_text(void) {
    KuiApp app = kui_app_create("svg", 1200, 800, KUI_APP_HEADLESS);
    KuiNode root = page(app, 1200, 800);
    for (int i = 0; i < 12; i++) {
        char key[16], letters[8] = {(char)('A' + i * 2), (char)('B' + i * 2), 0};
        snprintf(key, sizeof(key), "t%d", i);
        KuiNode node = at(app, KUI_TEXT, root, key, i % 4 * 300, i / 4 * 260, 300, 260);
        kui_node_text(app, node, letters);
        kui_node_f32(app, node, KUI_PROP_FONT_SIZE, 180);
        kui_node_color(app, node, KUI_PROP_TEXT_COLOR, 0x000000FF);
    }
    kui_frame_end(app);
    SDL_Surface *s = seen(app);
    for (int i = 0; i < 12; i++) CHECK(ink(s, 0, i % 4 * 300, i / 4 * 260, i % 4 * 300 + 300, i / 4 * 260 + 260) > 2000);
    SDL_DestroySurface(s);
    kui_app_destroy(app);
}

int main(void) {
    SDL_setenv_unsafe("KUI_HEADLESS", "1", 1);
    SDL_setenv_unsafe("KUI_SCALE", "1", 1);
    parsing();
    text();
    files();
    caches();
    scaled();
    large_first_text();
    if (failures) fprintf(stderr, "svg drawing: %d failures\n", failures);
    else puts("svg drawing passed");
    return failures ? 1 : 0;
}
