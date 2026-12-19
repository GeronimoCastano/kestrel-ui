/* SVG filter graphs, colour blending and the display-space gradient path.
 *
 * These cases pin the pieces the Batch 7 ports depended on: a region written in
 * objectBoundingBox units, the linear-light filter graph (blur, arithmetic
 * composite, noise, displacement and specular lighting), the CSS mix-blend-mode
 * pass, and the final colours at the probe points. */
#include "kui/kui.h"
#include "../src/internal.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void expect_rgb(SDL_Surface *surface, int x, int y, int er, int eg, int eb, int tolerance, int line) {
    Uint8 r = 0, g = 0, b = 0, a = 0;
    if (!SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a)) {
        fprintf(stderr, "FAIL %d: read (%d,%d)\n", line, x, y);
        failures++;
        return;
    }
    if (abs((int)r - er) > tolerance || abs((int)g - eg) > tolerance || abs((int)b - eb) > tolerance) {
        fprintf(stderr, "FAIL %d: (%d,%d) is %d,%d,%d, expected %d,%d,%d +- %d\n",
                line, x, y, r, g, b, er, eg, eb, tolerance);
        failures++;
    }
}
#define EXPECT(s, x, y, r, g, b, t) expect_rgb(s, x, y, r, g, b, t, __LINE__)

static KuiNode box_at(KuiApp app, KuiNode root, const char *key, double x, double y, double w, double h,
                      uint32_t fill) {
    KuiNode node = kui_node(app, KUI_BOX, root, key);
    kui_node_f32(app, node, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, node, KUI_PROP_LEFT, x);
    kui_node_f32(app, node, KUI_PROP_TOP, y);
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
    kui_node_color(app, node, KUI_PROP_FILL, fill);
    return node;
}

static SDL_Surface *snapshot(KuiApp app) {
    const char *dir = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-svg-filter-%llu.png", dir, (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    remove(path);
    return surface;
}

static void filter_scenes(void) {
    KuiApp app = kui_app_create("SVG filters", 360, 240, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 360);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 240);
    kui_node_color(app, root, KUI_PROP_FILL, 0x000000FFu);

    /* Region in objectBoundingBox units with bare zeroes: only the top-left quarter of the box
     * is painted, and the rest of the box shows the root rather than the unfiltered red source. */
    KuiNode region = box_at(app, root, "region", 10, 10, 40, 40, 0xFF0000FFu);
    kui_node_svg_filter(app, region,
        "<svg xmlns='http://www.w3.org/2000/svg'><filter id='region' x='0' y='0' width='50%' height='50%'>"
        "<feColorMatrix type='matrix' values='0 0 0 0 0  0 0 0 0 1  0 0 0 0 0  0 0 0 0 1'/>"
        "</filter></svg>");

    /* A white square on black, blurred with sigma 4. At the left edge the blur leaves half
     * coverage, and the compositor scales the encoded white by that alpha: 128, plus the
     * small contribution of the kernel's inside half. */
    KuiNode blur = box_at(app, root, "blur", 70, 10, 40, 40, 0xFFFFFFFFu);
    kui_node_svg_filter(app, blur,
        "<svg xmlns='http://www.w3.org/2000/svg'><filter id='blur'>"
        "<feGaussianBlur stdDeviation='4'/></filter></svg>");

    /* Source plus its own blur through arithmetic composite: #404040 is linear 0.051; doubling it
     * and encoding gives about 90. */
    KuiNode sum = box_at(app, root, "sum", 130, 10, 40, 40, 0x404040FFu);
    kui_node_svg_filter(app, sum,
        "<svg xmlns='http://www.w3.org/2000/svg'><filter id='sum'>"
        "<feGaussianBlur in='SourceGraphic' stdDeviation='4' result='b'/>"
        "<feComposite in='SourceGraphic' in2='b' operator='arithmetic' k1='0' k2='1' k3='1' k4='0'/>"
        "</filter></svg>");

    /* Three turbulence boxes: the same seed must repeat exactly, another seed must differ. */
    const char *noise_filter = "<svg xmlns='http://www.w3.org/2000/svg'>"
        "<filter id='n'>"
        "<feTurbulence type='fractalNoise' baseFrequency='0.1' numOctaves='2' seed='%d'/>"
        "</filter></svg>";
    char markup[512];
    const double xs[3] = {190, 250, 310};
    for (int i = 0; i < 3; i++) {
        KuiNode n = box_at(app, root, i == 0 ? "noise-a" : i == 1 ? "noise-b" : "noise-c", xs[i], 10, 40, 40,
                           0xFFFFFFFFu);
        snprintf(markup, sizeof(markup), noise_filter, i == 2 ? 2 : 1);
        kui_node_svg_filter(app, n, markup);
    }

    /* Anisotropic displacement, mapped from one octave of noise. */
    KuiNode displaced = box_at(app, root, "displaced", 10, 100, 40, 20, 0xFF4040FFu);
    kui_node_svg_filter(app, displaced,
        "<svg xmlns='http://www.w3.org/2000/svg'><filter id='d'>"
        "<feTurbulence type='fractalNoise' baseFrequency='0.15' numOctaves='1' seed='3' result='n'/>"
        "<feDisplacementMap in='SourceGraphic' in2='n' scale='8 12' xChannelSelector='R' yChannelSelector='G'/>"
        "</filter></svg>");

    /* Thresholded, blurred noise lit by a distant white light: a mostly dark box with highlights. */
    KuiNode spec = box_at(app, root, "spec", 130, 100, 40, 40, 0x000000FFu);
    kui_node_svg_filter(app, spec,
        "<svg xmlns='http://www.w3.org/2000/svg'><filter id='s'>"
        "<feTurbulence type='fractalNoise' baseFrequency='0.1' numOctaves='1' seed='1' result='noise'/>"
        "<feGaussianBlur in='noise' stdDeviation='2' result='blur'/>"
        "<feColorMatrix in='blur' mode='matrix' values='1 0 0 0 0  0 1 0 0 0  0 0 1 0 0  0 0 0 20 -9' result='liquid'/>"
        "<feSpecularLighting in='liquid' surfaceScale='4' specularConstant='1' specularExponent='20' lighting-color='white' result='spec'>"
        "<feDistantLight azimuth='235' elevation='50'/></feSpecularLighting>"
        "</filter></svg>");

    /* Blur and source merged: the centre keeps the white source, the outside keeps the halo. */
    KuiNode merged = box_at(app, root, "merged", 190, 100, 40, 40, 0xFFFFFFFFu);
    kui_node_svg_filter(app, merged,
        "<svg xmlns='http://www.w3.org/2000/svg'><filter id='b'>"
        "<feGaussianBlur stdDeviation='6' result='b'/>"
        "<feMerge><feMergeNode in='b'/><feMergeNode in='SourceGraphic'/></feMerge>"
        "</filter></svg>");

    /* CSS multiply: #3366CC overlaid by #FF8800 gives (51,54,0). */
    KuiNode back = box_at(app, root, "back", 240, 100, 80, 60, 0x3366CCFFu);
    (void)back;
    KuiNode blend = box_at(app, root, "blend", 280, 130, 70, 40, 0xFF8800FFu);
    kui_node_f32(app, blend, KUI_PROP_MIX_BLEND_MODE, 1.0 /* mix-blend-mode: multiply */);

    /* feBlend multiplies in the filter's linear colour space: #808080 squared is linear 0.0466,
     * which encodes as 61, not the 16 an encoded-space multiply would give. */
    KuiNode filtered_blend = box_at(app, root, "filtered-blend", 10, 180, 40, 20, 0x808080FFu);
    kui_node_svg_filter(app, filtered_blend,
        "<svg xmlns='http://www.w3.org/2000/svg'><filter id='fb'>"
        "<feBlend in='SourceGraphic' in2='SourceGraphic' mode='multiply'/>"
        "</filter></svg>");

    kui_frame_end(app);
    SDL_Surface *surface = snapshot(app);
    if (surface != NULL) {
        EXPECT(surface, 20, 20, 0, 255, 0, 3);       /* inside the 50% region */
        EXPECT(surface, 35, 35, 0, 0, 0, 3);         /* outside it, unfiltered source hidden */
        EXPECT(surface, 90, 30, 255, 255, 255, 3);   /* blur centre */
        EXPECT(surface, 70, 30, 140, 140, 140, 8);   /* half coverage at the edge */
        EXPECT(surface, 150, 30, 90, 90, 90, 6);     /* arithmetic source + blur */
        EXPECT(surface, 300, 150, 51, 54, 0, 6);     /* multiply overlap */
        EXPECT(surface, 260, 110, 51, 102, 204, 4);  /* back alone */
        EXPECT(surface, 330, 150, 0, 0, 0, 4);       /* multiply over the black root */
        EXPECT(surface, 30, 190, 61, 61, 61, 4);     /* feBlend multiply in linear light */

        /* Same seed repeats byte for byte; the second seed is a different image. */
        int same = 0, different = 0, bright = 0, dark = 0;
        for (int y = 14; y < 46; y++) {
            for (int x = 194; x < 226; x++) {
                Uint8 r1, g1, b1, a1, r2, g2, b2, a2, r3, g3, b3, a3;
                SDL_ReadSurfacePixel(surface, x, y, &r1, &g1, &b1, &a1);
                SDL_ReadSurfacePixel(surface, x + 60, y, &r2, &g2, &b2, &a2);
                SDL_ReadSurfacePixel(surface, x + 120, y, &r3, &g3, &b3, &a3);
                if (abs((int)r1 - (int)r2) <= 1 && abs((int)g1 - (int)g2) <= 1 && abs((int)b1 - (int)b2) <= 1) same++;
                if (abs((int)r1 - (int)r3) > 8 || abs((int)g1 - (int)g3) > 8 || abs((int)b1 - (int)b3) > 8) different++;
                if (g1 > 140) bright++;
                if (g1 < 40) dark++;
            }
        }
        CHECK(same == 1024);
        CHECK(different > 500);
        int lo = 255, hi = 0;
        for (int y = 14; y < 46; y++) for (int x = 194; x < 226; x++) {
            Uint8 r, g, b, a;
            SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a);
            if (g < lo) lo = g;
            if (g > hi) hi = g;
        }
        CHECK(hi - lo > 70);

        int displaced_red = 0, spec_bright = 0, spec_dark = 0, merge_halo = 0;
        for (int y = 95; y < 125; y++) {
            for (int x = 5; x < 55; x++) {
                Uint8 r, g, b, a;
                SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a);
                if (r > 100 && r > g + 30) displaced_red++;
            }
        }
        for (int y = 104; y < 136; y++) {
            for (int x = 134; x < 166; x++) {
                Uint8 r, g, b, a;
                SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a);
                if (g > 80) spec_bright++;
                if (g < 10) spec_dark++;
            }
        }
        for (int y = 110; y < 130; y++) {
            Uint8 r, g, b, a;
            SDL_ReadSurfacePixel(surface, 186, y, &r, &g, &b, &a);
            if (g > 6 && g < 220) merge_halo++;
        }
        CHECK(displaced_red > 300);
        CHECK(spec_bright > 20 && spec_dark > 150);
        CHECK(merge_halo > 10);
        SDL_DestroySurface(surface);
    }
    kui_app_destroy(app);
}


static void parser_checks(void) {
    KuiApp app = kui_app_create("SVG filter parser", 10, 10, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    KuiAppRec *rec = kui_internal_app(app);
    const char *graph =
        "<svg xmlns='http://www.w3.org/2000/svg'><filter id='p' x='0' y='0' width='50%' height='80%'>"
        "<feGaussianBlur in='SourceGraphic' stdDeviation='2 3' result='b'/>"
        "<feTurbulence type='turbulence' baseFrequency='0.05 0.1' numOctaves='2.5' seed='7' result='n'/>"
        "<feDisplacementMap in='SourceAlpha' in2='n' scale='8 12' xChannelSelector='B' yChannelSelector='A' result='d'/>"
        "<feSpecularLighting in='d' surfaceScale='4' specularConstant='1.5' specularExponent='20' lighting-color='#ff8000' result='s'/>"
        "<feBlend in='b' in2='s' mode='multiply' result='bl'/>"
        "<feMerge><feMergeNode in='bl'/><feMergeNode in='d'/></feMerge>"
        "</filter></svg>";
    int first = kui_svg_filter_register(rec, 0x1111111111111111ull, graph);
    int second = kui_svg_filter_register(rec, 0x2222222222222222ull, graph);
    KuiSvgFilter *a = kui_svg_filter_get(rec, first);
    KuiSvgFilter *b = kui_svg_filter_get(rec, second);
    CHECK(a != NULL && b != NULL);
    if (a != NULL && b != NULL) {
        CHECK(a->count == 6 && a->output_node == 5);
        CHECK(fabs(a->region[0]) < 1e-9 && fabs(a->region[1]) < 1e-9 &&
              fabs(a->region[2] - 0.5) < 1e-9 && fabs(a->region[3] - 0.8) < 1e-9);
        KuiSvgFilterNode *blur = &a->nodes[0];
        CHECK(blur->type == KUI_SVG_BLUR && blur->in_a == -1 && fabs(blur->sigma_x - 2) < 1e-9 &&
              fabs(blur->sigma_y - 3) < 1e-9);
        KuiSvgFilterNode *noise = &a->nodes[1];
        CHECK(noise->type == KUI_SVG_TURBULENCE && fabs(noise->frequency_x - 0.05) < 1e-9 &&
              fabs(noise->frequency_y - 0.1) < 1e-9 && fabs(noise->octaves - 2.5) < 1e-9 &&
              fabs(noise->seed - 7) < 1e-9 && noise->noise_type == 1 && noise->noise != NULL);
        KuiSvgFilterNode *displace = &a->nodes[2];
        CHECK(displace->type == KUI_SVG_DISPLACEMENT && displace->in_a == -2 && displace->in_b == 1 &&
              fabs(displace->scale_x - 8) < 1e-9 && fabs(displace->scale_y - 12) < 1e-9 &&
              displace->x_channel == 2 && displace->y_channel == 3);
        KuiSvgFilterNode *spec = &a->nodes[3];
        CHECK(spec->type == KUI_SVG_SPECULAR && spec->in_a == 2 && fabs(spec->surface_scale - 4) < 1e-9 &&
              fabs(spec->specular_constant - 1.5) < 1e-9 && fabs(spec->specular_exponent - 20) < 1e-9);
        CHECK(fabs(spec->light[0] - 1) < 1e-3 && fabs(spec->light[1] - 0.21586) < 1e-3 &&
              fabs(spec->light[2]) < 1e-3);
        CHECK(spec->azimuth == 0 && spec->elevation == 0); /* no child on this direct node */
        KuiSvgFilterNode *blend = &a->nodes[4];
        CHECK(blend->type == KUI_SVG_BLEND && blend->in_a == 0 && blend->in_b == 3 && blend->blend_mode == 1);
        KuiSvgFilterNode *merge = &a->nodes[5];
        CHECK(merge->type == KUI_SVG_MERGE && merge->merge_count == 2 && merge->merge_in[0] == 4 &&
              merge->merge_in[1] == 2);
        CHECK(a->nodes[1].noise_hash == b->nodes[1].noise_hash);
        CHECK(a->nodes[1].noise[0] == b->nodes[1].noise[0]);
    }
    char other[2048];
    const char *from = strstr(graph, "seed='7'");
    CHECK(from != NULL);
    if (from != NULL) {
        size_t before = (size_t)(from - graph);
        snprintf(other, sizeof(other), "%.*sseed='8'%s", (int)before, graph, from + 7);
        int third = kui_svg_filter_register(rec, 0x3333333333333333ull, other);
        KuiSvgFilter *different = kui_svg_filter_get(rec, third);
        CHECK(different != NULL);
        if (different != NULL) CHECK(different->nodes[1].noise_hash != (a ? a->nodes[1].noise_hash : 0));
    }
    /* The child light is parsed as part of its feSpecularLighting element. */
    const char *lit = "<filter id='l' x='0' y='0' width='100%' height='100%'>"
        "<feSpecularLighting surfaceScale='1' specularConstant='1' specularExponent='1' lighting-color='white' result='s'>"
        "<feDistantLight azimuth='235' elevation='50'/></feSpecularLighting></filter>";
    int id_lit = kui_svg_filter_register(rec, 0x4444444444444444ull, lit);
    KuiSvgFilter *filter_lit = kui_svg_filter_get(rec, id_lit);
    CHECK(filter_lit != NULL && filter_lit->count == 1);
    if (filter_lit != NULL) {
        CHECK(fabs(filter_lit->nodes[0].azimuth - 235) < 1e-9 &&
              fabs(filter_lit->nodes[0].elevation - 50) < 1e-9);
    }
    kui_app_destroy(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    parser_checks();
    filter_scenes();
    if (failures != 0) {
        fprintf(stderr, "%d svg filter check(s) failed\n", failures);
        return 1;
    }
    printf("svg filter tests passed\n");
    return 0;
}
