/* Fonts with colours: the painter for outlines (text_color.c), the small copies of large pictures, the way
 * through the glyph atlas, and the emoji of this computer. tests/fixtures/color_font.py makes the font. */
#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ft2build.h>
#include FT_FREETYPE_H

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

typedef struct { unsigned char *pixels; int w, h, left, top; } Picture;

static bool letter(FT_Face face, char name, double size, double shift, bool light, Picture *out) {
    memset(out, 0, sizeof(*out));
    return kui_color_glyph(face, FT_Get_Char_Index(face, (FT_ULong)name), size, shift, light, &out->pixels, &out->w, &out->h,
                           &out->left, &out->top);
}

/* Red, green, blue and alpha of a pixel, within one step. */
static bool is(const Picture *p, int x, int y, int r, int g, int b, int a) {
    if (x >= p->w || y >= p->h) return false;
    const unsigned char *at = p->pixels + ((size_t)y * (size_t)p->w + (size_t)x) * 4;
    return abs(at[2] - r) <= 1 && abs(at[1] - g) <= 1 && abs(at[0] - b) <= 1 && abs(at[3] - a) <= 1;
}

static bool sized(const Picture *p, int w, int h, int left, int top) {
    return p->w == w && p->h == h && p->left == left && p->top == top;
}

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    if (app == NULL) return 1;
    app->node_capacity = KUI_MAX_NODES;
    app->nodes = calloc((size_t)app->node_capacity, sizeof(KuiNodeRec));
    if (app->nodes == NULL || !kui_text_init_fonts(app)) return 1;
    int slot = KUI_FONT_SLOT_FIRST;
    CHECK(kui_text_font_load(app, slot, KUI_SOURCE_DIR "/tests/fixtures/color.ttf", 400, false));
    FT_Face face = app->faces[slot];
    if (face == NULL) return 1;

    Picture p;
    CHECK(letter(face, 'A', 20, 0, false, &p) && sized(&p, 20, 20, 0, 20) && is(&p, 0, 0, 255, 0, 0, 255) && is(&p, 19, 19, 255, 0, 0, 255));
    free(p.pixels);
    /* Half a pixel to the right, the edges cover half of their pixels. */
    CHECK(letter(face, 'A', 20, 0.5, false, &p) && sized(&p, 21, 20, 0, 20) && is(&p, 0, 9, 128, 0, 0, 128) && is(&p, 20, 9, 128, 0, 0, 128));
    free(p.pixels);
    /* From red to blue, left to right, although the font turns the line a little. */
    CHECK(letter(face, 'B', 100, 0, false, &p) && is(&p, 0, 0, 254, 0, 1, 255) && is(&p, 25, 80, 190, 0, 65, 255) && is(&p, 99, 50, 1, 0, 254, 255));
    free(p.pixels);
    /* Blue, kept only where the red half lies. */
    CHECK(letter(face, 'C', 20, 0, false, &p) && sized(&p, 10, 20, 0, 20) && is(&p, 4, 4, 0, 0, 255, 255));
    free(p.pixels);
    CHECK(letter(face, 'D', 20, 0, false, &p) && sized(&p, 20, 10, 0, 10) && is(&p, 19, 5, 255, 0, 0, 255));
    free(p.pixels);
    /* The older form of the table: one layer on the other. */
    CHECK(letter(face, 'E', 20, 0, false, &p) && sized(&p, 20, 20, 0, 20) && is(&p, 5, 5, 0, 0, 255, 255) && is(&p, 15, 5, 255, 0, 0, 255));
    free(p.pixels);
    /* A glyph that contains itself ends, and shows nothing. */
    CHECK(letter(face, 'F', 20, 0, false, &p) && p.w == 0 && p.h == 0);
    free(p.pixels);
    CHECK(letter(face, 'G', 100, 0, false, &p) && is(&p, 50, 50, 252, 0, 3, 255) && is(&p, 0, 0, 0, 0, 255, 255));
    free(p.pixels);
    /* Around the middle against the clock: red above, blue below. */
    CHECK(letter(face, 'H', 20, 0, false, &p) && is(&p, 3, 3, 255, 0, 0, 255) && is(&p, 16, 3, 255, 0, 0, 255) && is(&p, 3, 16, 0, 0, 255, 255));
    free(p.pixels);
    /* The colour of the text itself, half as strong. */
    CHECK(letter(face, 'I', 20, 0, false, &p) && is(&p, 9, 9, 0, 0, 0, 128));
    free(p.pixels);
    CHECK(letter(face, 'I', 20, 0, true, &p) && is(&p, 9, 9, 128, 128, 128, 128));
    free(p.pixels);
    CHECK(!letter(face, 'Z', 20, 0, false, &p));

    /* Four pixels become one. The edge of the picture stays at its place. */
    unsigned char strike[4 * 4 * 4];
    for (int i = 0; i < 16; i++) memcpy(strike + i * 4, i % 4 < 2 ? (unsigned char[]){0, 0, 200, 200} : (unsigned char[]){100, 0, 0, 100}, 4);
    CHECK(kui_color_strike(strike, 16, 4, 4, 2.0, 2, 4, &p.pixels, &p.w, &p.h, &p.left, &p.top) && sized(&p, 2, 2, 1, 2) &&
          is(&p, 0, 0, 200, 0, 0, 200) && is(&p, 1, 1, 0, 0, 100, 100));
    free(p.pixels);
    CHECK(kui_color_strike(strike, 16, 4, 4, 2.0, 1, 4, &p.pixels, &p.w, &p.h, &p.left, &p.top) && sized(&p, 3, 2, 0, 2) &&
          is(&p, 0, 0, 100, 0, 0, 100) && is(&p, 1, 0, 100, 0, 50, 150));
    free(p.pixels);

    /* Through the atlas: each letter once, however often it is drawn. */
    app->text_face = slot;
    app->render_scale = 2;
    KuiQuad quads[64];
    CHECK(kui_text_emit(app, "AZ", 20, 0, 0, 0x112233FFu, quads, 64) == 2);
    CHECK(quads[0].points[2] == 1.0f && quads[0].w == 20.0f && quads[0].h == 20.0f && quads[1].points[2] == 0.0f);
    int glyphs = app->glyph_count;
    CHECK(kui_text_emit(app, "ZA", 20, 0, 40, 0x112233FFu, quads, 64) == 2 && app->glyph_count == glyphs);

    /* The emoji of this computer, where it has any: one glyph in the text's own size, kept for the next time. */
    app->text_face = 0;
    int count = kui_text_emit(app, "\xF0\x9F\x98\x80", 20, 0, 0, 0x112233FFu, quads, 64);
    if (app->faces[KUI_FACE_COLOR_EMOJI] != NULL) {
        glyphs = app->glyph_count;
        CHECK(count == 1 && quads[0].points[2] == 1.0f && quads[0].w > 14.0f && quads[0].w < 32.0f && quads[0].h > 14.0f && quads[0].h < 32.0f);
        CHECK(kui_text_emit(app, "\xF0\x9F\x98\x80 ", 20, 0, 40, 0x112233FFu, quads, 64) >= 1 && app->glyph_count <= glyphs + 1);
        double width = 0, height = 0;
        kui_text_measure(app, "\xF0\x9F\x98\x80", 20, &width, &height);
        CHECK(width > 16.0 && width < 32.0);
        /* A star is a picture without the selector too. */
        CHECK(kui_text_emit(app, "\xE2\xAD\x90", 20, 0, 0, 0x112233FFu, quads, 64) == 1 && quads[0].points[2] == 1.0f);
    } else puts("this computer has no emoji font");

    /* A Mac has fonts for these, and so has the Windows of the project's own test runs. */
    bool must = getenv("KUI_TEST_FONTS") != NULL;
#ifdef __APPLE__
    must = true;
#endif
    if (must) {
        CHECK(app->faces[KUI_FACE_COLOR_EMOJI] != NULL);
        const char *scripts[] = {"\xE0\xB9\x84\xE0\xB8\x97\xE0\xB8\xA2" /* Thai */, "\xE1\x83\xA5\xE1\x83\x90" /* Georgian */,
                                 "\xE0\xAE\xA4\xE0\xAE\xAE" /* Tamil */, "\xD5\x80\xD5\xA1" /* Armenian */};
        for (int i = 0; i < 4; i++) {
            CHECK(kui_text_emit(app, scripts[i], 20, 0, 0, 0x112233FFu, quads, 64) >= 2);
            /* Glyph 0 is the box that stands for a missing character. */
            for (int g = 0; g < app->glyph_count; g++)
                if (app->glyphs[g].glyph_id == 0) { fprintf(stderr, "FAIL script %d shows a box\n", i); failures++; break; }
        }
    }

    CHECK(kui_emoji_codepoint(0x1F600) && kui_emoji_codepoint(0x2B50) && kui_emoji_codepoint(0x2705));
    CHECK(!kui_emoji_codepoint('1') && !kui_emoji_codepoint(0x2764) && !kui_emoji_codepoint(0x2192) && !kui_emoji_codepoint(0x4E00));
    kui_text_shutdown(app);
    free(app->nodes);
    free(app);
    if (failures == 0) puts("text color tests passed");
    return failures ? 1 : 0;
}
