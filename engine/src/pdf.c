/* Writes scenes to a PDF file. A sheet is a scene without a window. Its frame ends as the list of quads that a
 * renderer would draw, and here each quad becomes the PDF operators for the same shape. Text stays text, so a
 * reader can select, search and copy it, and paths keep their curves. PDF has no blur, so a shadow becomes a
 * small picture, and so does the rare fill that PDF cannot describe.
 *
 * Glyphs go in as Type 3 fonts, whose letters are outlines. That holds for every font the engine draws,
 * among them variable fonts, which PDF cannot embed. */
#include "internal.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../../third_party/stb_image_write.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

static void jpeg_part(void *context, void *data, int size) {
    SDL_IOStream *out = context;
    if (size > 0) SDL_WriteIO(out, data, (size_t)size);
}

bool kui_write_jpeg(const char *path, const unsigned char *rgb, int width, int height) {
    SDL_IOStream *out = SDL_IOFromFile(path, "wb");
    if (out == NULL) return false;
    bool made = stbi_write_jpg_to_func(jpeg_part, out, width, height, 3, rgb, 88) != 0;
    bool wrote = SDL_GetIOStatus(out) != SDL_IO_STATUS_ERROR;
    return SDL_CloseIO(out) && made && wrote;
}

/* A scene measures 96 units to the inch, as a browser does, and a PDF 72 points. */
#define POINTS 0.75
#define FONT_GLYPHS 255
#define ARC 0.5522847498

typedef struct { char *data; size_t size, room; bool failed; } Buffer;

typedef struct {
    uint64_t key, shape;
    int same_as; /* the glyph with the same outline that is in the file, or itself */
    float width;
    Buffer outline;
    float box[4];
    char text[32];
} Glyph;

typedef struct { uint64_t key; int object; } Picture;
typedef struct KuiPdf KuiPdf;

struct KuiPdf {
    Buffer file, page;
    size_t *offsets;
    int objects, object_room;
    int *pages, page_count, page_room;
    double width, height;
    Glyph *glyphs;
    int glyph_count, glyph_room;
    Picture *pictures;
    int picture_count, picture_room;
    int *shadings, shading_count, shading_room;
    bool alphas[256];
    char *title;
    bool failed, saved;
    /* The page being written: its height, what it clips to and the state that its operators left. */
    bool open;
    float clip[4];
    int chain;
    bool clipped;
    int alpha;
    uint32_t color;
    bool colored;
};

static void grow(Buffer *b, size_t more) {
    if (b->failed || b->size + more + 1 <= b->room) return;
    size_t room = b->room > 0 ? b->room : 1024;
    while (room < b->size + more + 1) room *= 2;
    char *data = realloc(b->data, room);
    if (data == NULL) { b->failed = true; return; }
    b->data = data;
    b->room = room;
}

static void put_bytes(Buffer *b, const void *data, size_t size) {
    grow(b, size);
    if (b->failed) return;
    memcpy(b->data + b->size, data, size);
    b->size += size;
}

static void put(Buffer *b, const char *format, ...) {
    va_list args;
    va_start(args, format);
    char line[512];
    int size = vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (size > 0) put_bytes(b, line, (size_t)size < sizeof(line) ? (size_t)size : sizeof(line) - 1);
}

/* A number with at most three decimals and a point, whatever the language of the system writes. */
static void number(Buffer *b, double value) {
    long long scaled = isfinite(value) ? llround(value * 1000.0) : 0;
    char text[40];
    int at = (int)sizeof(text);
    bool negative = scaled < 0;
    unsigned long long left = negative ? (unsigned long long)-scaled : (unsigned long long)scaled;
    int decimals = 3;
    while (decimals > 0 && left % 10 == 0) { left /= 10; decimals--; }
    for (int i = 0; i < decimals; i++) { text[--at] = (char)('0' + left % 10); left /= 10; }
    if (decimals > 0) text[--at] = '.';
    do { text[--at] = (char)('0' + left % 10); left /= 10; } while (left > 0);
    if (negative) text[--at] = '-';
    put_bytes(b, text + at, sizeof(text) - (size_t)at);
    put_bytes(b, " ", 1);
}

static void numbers(Buffer *b, const double *values, int count, const char *operator_name) {
    for (int i = 0; i < count; i++) number(b, values[i]);
    put(b, "%s\n", operator_name);
}
#define OP(b, name, ...) numbers(b, (double[]){__VA_ARGS__}, (int)(sizeof((double[]){__VA_ARGS__}) / sizeof(double)), name)

static bool make_room(void **table, int *room, int need, size_t size) {
    if (need <= *room) return true;
    int next = *room > 0 ? *room * 2 : 16;
    while (next < need) next *= 2;
    void *grown = realloc(*table, (size_t)next * size);
    if (grown == NULL) return false;
    memset((char *)grown + (size_t)*room * size, 0, (size_t)(next - *room) * size);
    *table = grown;
    *room = next;
    return true;
}

/* Objects 1 to 3 are the catalog, the page tree and the resources, which close writes last. */
static int reserve_object(KuiPdf *pdf) {
    if (!make_room((void **)&pdf->offsets, &pdf->object_room, pdf->objects + 2, sizeof(size_t))) {
        pdf->failed = true;
        return 0;
    }
    return ++pdf->objects;
}

static void begin_object(KuiPdf *pdf, int id) {
    if (id > 0 && id <= pdf->objects) pdf->offsets[id] = pdf->file.size;
    put(&pdf->file, "%d 0 obj\n", id);
}

static void end_object(KuiPdf *pdf) { put(&pdf->file, "\nendobj\n"); }

/* `entries` are the stream's other dictionary entries. */
static int stream(KuiPdf *pdf, int id, const char *entries, const void *data, size_t size) {
    if (id == 0) id = reserve_object(pdf);
    int packed_size = 0;
    unsigned char *packed = size > 0 && size < INT_MAX / 2 ? stbi_zlib_compress((unsigned char *)data, (int)size, &packed_size, 8) : NULL;
    bool smaller = packed != NULL && (size_t)packed_size < size;
    begin_object(pdf, id);
    put(&pdf->file, "<<%s /Length %zu%s>>\nstream\n", entries, smaller ? (size_t)packed_size : size,
        smaller ? " /Filter /FlateDecode" : "");
    put_bytes(&pdf->file, smaller ? (const void *)packed : data, smaller ? (size_t)packed_size : size);
    put(&pdf->file, "\nendstream");
    end_object(pdf);
    STBIW_FREE(packed);
    return id;
}

/* A string as UTF-16, which every reader shows. */
static void text_string(Buffer *b, const char *text) {
    put(b, "<FEFF");
    while (*text != '\0') {
        size_t left = strlen(text);
        Uint32 cp = SDL_StepUTF8(&text, &left);
        if (cp >= 0x10000) put(b, "%04X%04X", 0xD800 + ((cp - 0x10000) >> 10), 0xDC00 + ((cp - 0x10000) & 0x3FF));
        else put(b, "%04X", (unsigned)cp);
    }
    put(b, ">");
}

/* ---- Paths ---- */

static void rounded(Buffer *b, double x, double y, double w, double h, const double rx[4], const double ry[4]) {
    if (rx[0] + rx[1] + rx[2] + rx[3] + ry[0] + ry[1] + ry[2] + ry[3] <= 0.0) { OP(b, "re", x, y, w, h); return; }
    /* The corners are top left, top right, bottom left and bottom right, as in a quad. */
    double r = x + w, d = y + h, k = 1.0 - ARC;
    OP(b, "m", x + rx[0], y);
    OP(b, "l", r - rx[1], y);
    OP(b, "c", r - rx[1] * k, y, r, y + ry[1] * k, r, y + ry[1]);
    OP(b, "l", r, d - ry[3]);
    OP(b, "c", r, d - ry[3] * k, r - rx[3] * k, d, r - rx[3], d);
    OP(b, "l", x + rx[2], d);
    OP(b, "c", x + rx[2] * k, d, x, d - ry[2] * k, x, d - ry[2]);
    OP(b, "l", x, y + ry[0]);
    OP(b, "c", x, y + ry[0] * k, x + rx[0] * k, y, x + rx[0], y);
    put(b, "h\n");
}

static void round_box(Buffer *b, double x, double y, double w, double h, const float radii[4]) {
    double r[4], most = fmin(w, h) * 0.5;
    for (int i = 0; i < 4; i++) r[i] = fmin(fmax(radii[i], 0.0), most);
    rounded(b, x, y, w, h, r, r);
}

static void oval_box(Buffer *b, double x, double y, double w, double h, double ex, double ey) {
    double rx[4], ry[4];
    for (int i = 0; i < 4; i++) { rx[i] = fmin(ex, w * 0.5); ry[i] = fmin(ey, h * 0.5); }
    rounded(b, x, y, w, h, rx, ry);
}

/* An arc from one angle to another, in pieces of at most a quarter turn. */
static void arc(Buffer *b, double cx, double cy, double radius, double from, double to, const char *start) {
    int steps = (int)ceil(fabs(to - from) / (SDL_PI_D / 2.0) - 1e-9);
    if (steps < 1) steps = 1;
    double step = (to - from) / steps, handle = 4.0 / 3.0 * tan(step / 4.0) * radius;
    OP(b, start, cx + cos(from) * radius, cy + sin(from) * radius);
    for (int i = 0; i < steps; i++) {
        double a = from + step * i, z = a + step;
        OP(b, "c", cx + cos(a) * radius - sin(a) * handle, cy + sin(a) * radius + cos(a) * handle,
           cx + cos(z) * radius + sin(z) * handle, cy + sin(z) * radius - cos(z) * handle,
           cx + cos(z) * radius, cy + sin(z) * radius);
    }
}

/* ---- Glyphs ---- */

/* Finds or adds the outline of a glyph that text.c is placing, and notes it in the glyph's quad: which one it
 * is, and where its pen stands from the corner of the quad, which later steps may move. */
void kui_pdf_glyph(KuiAppRec *app, KuiQuad *quad, int face_index, unsigned int glyph_id, int size64, double pen_x,
                   double baseline, const char *text, int length) {
    KuiPdf *pdf = app->pdf;
    FT_Face face = app->faces[face_index];
    if (app->text_blur_q > 0 || !FT_IS_SCALABLE(face) || quad->points[2] > 0.5f) return;
    /* Two sheets of a file may have the same font at different places in their lists. */
    int key_parts[] = {(int)glyph_id, size64, app->text_font_weight, app->text_italic, (int)face->num_glyphs, (int)face->style_flags};
    uint64_t key = kui_hash_block(1469598103934665603ull, key_parts, sizeof(key_parts));
    if (face->family_name != NULL) key = kui_hash_block(key, face->family_name, strlen(face->family_name));
    if (face->style_name != NULL) key = kui_hash_block(key, face->style_name, strlen(face->style_name));
    /* A font may draw two letters alike, as the Latin and the Cyrillic e. A reader copies the right one. */
    key = kui_hash_block(key, text, (size_t)length);
    int at = 0;
    while (at < pdf->glyph_count && pdf->glyphs[at].key != key) at++;
    if (at == pdf->glyph_count) {
        if (!make_room((void **)&pdf->glyphs, &pdf->glyph_room, at + 1, sizeof(Glyph))) { pdf->failed = true; return; }
        KuiTextOutline shape = {0};
        kui_text_glyph_outline(app, face_index, glyph_id, size64, 1000.0 * 64.0 / size64, &shape);
        Glyph *glyph = &pdf->glyphs[at];
        *glyph = (Glyph){.key = key, .same_as = at};
        for (int i = 0; i < length && i < (int)sizeof(glyph->text) - 1; i++) glyph->text[i] = text[i];
        float *box = glyph->box;
        box[0] = box[1] = 1e9f;
        box[2] = box[3] = -1e9f;
        bool open = false;
        for (int i = 0; i < shape.count;) {
            int op = (int)shape.points[i], points = op == KUI_OUTLINE_CURVE ? 3 : 1;
            if (op == KUI_OUTLINE_MOVE && open) put(&glyph->outline, "h\n");
            open = true;
            i += 2;
            for (int p = 0; p < points; p++, i += 2) {
                double x = shape.points[i], y = -shape.points[i + 1];
                box[0] = fminf(box[0], (float)x); box[1] = fminf(box[1], (float)y);
                box[2] = fmaxf(box[2], (float)x); box[3] = fmaxf(box[3], (float)y);
                /* A thousandth of the font size is finer than any printer. */
                number(&glyph->outline, round(x * 10.0) / 10.0);
                number(&glyph->outline, round(y * 10.0) / 10.0);
            }
            put(&glyph->outline, op == KUI_OUTLINE_MOVE ? "m\n" : op == KUI_OUTLINE_LINE ? "l\n" : "c\n");
        }
        if (open) put(&glyph->outline, "h\n");
        free(shape.points);
        glyph->width = shape.width;
        glyph->shape = kui_hash_block(1469598103934665603ull, glyph->outline.data, glyph->outline.size);
        glyph->shape = kui_hash_block(glyph->shape, &glyph->width, sizeof(glyph->width));
        glyph->shape = kui_hash_block(glyph->shape, glyph->text, strlen(glyph->text));
        for (int i = 0; i < at; i++) {
            if (pdf->glyphs[i].shape != glyph->shape || pdf->glyphs[i].same_as != i) continue;
            glyph->same_as = i;
            free(glyph->outline.data);
            glyph->outline = (Buffer){0};
            break;
        }
        pdf->glyph_count++;
    }
    quad->border[0] = (float)(pdf->glyphs[at].same_as + 1);
    quad->border[1] = (float)(pen_x - quad->x);
    quad->border[2] = (float)(baseline - quad->y);
    quad->border[3] = (float)(size64 / 64.0);
}

/* ---- The state of a page ---- */

static void color_state(KuiPdf *pdf, const float color[4]) {
    Buffer *b = &pdf->page;
    int alpha = (int)lroundf(fminf(fmaxf(color[3], 0.0f), 1.0f) * 255.0f);
    if (alpha != pdf->alpha) {
        put(b, "/A%d gs\n", alpha);
        pdf->alphas[alpha] = true;
        pdf->alpha = alpha;
    }
    uint32_t rgb = 0;
    for (int i = 0; i < 3; i++) rgb = rgb << 8 | (uint32_t)lroundf(fminf(fmaxf(color[i], 0.0f), 1.0f) * 255.0f);
    if (pdf->colored && rgb == pdf->color) return;
    double c[3] = {(rgb >> 16) / 255.0, ((rgb >> 8) & 0xFF) / 255.0, (rgb & 0xFF) / 255.0};
    numbers(b, c, 3, "rg");
    numbers(b, c, 3, "RG");
    pdf->color = rgb;
    pdf->colored = true;
}

static void forget_state(KuiPdf *pdf) {
    pdf->alpha = 255;
    pdf->colored = false;
}

static void end_clip(KuiPdf *pdf) {
    if (pdf->clipped) put(&pdf->page, "Q\n");
    pdf->clipped = false;
    forget_state(pdf);
}

static void use_clip(KuiAppRec *app, KuiPdf *pdf, const KuiQuad *q) {
    int chain = q->clip_chain > 0 && q->clip_chain < app->clip_chain_count ? q->clip_chain : 0;
    if (pdf->clipped && chain == pdf->chain && memcmp(pdf->clip, q->clip, sizeof(pdf->clip)) == 0) return;
    end_clip(pdf);
    Buffer *b = &pdf->page;
    put(b, "q\n");
    OP(b, "re", q->clip[0], q->clip[1], q->clip[2] - q->clip[0], q->clip[3] - q->clip[1]);
    put(b, "W n\n");
    const KuiClipChain *c = &app->clip_chains[chain];
    int count = chain > 0 ? (int)(c->count[0] + 0.5f) : 0;
    for (int i = 0; i < count && i < KUI_MAX_CLIP_DEPTH; i++) {
        /* The chain keeps the way back to the box's own space. The path is drawn there, and the way back is taken
         * again after it, so what follows lies where it did. */
        const float *t = c->xform[i], *r = c->rect[i];
        double det = t[0] * t[3] - t[1] * t[2];
        if (fabs(det) < 1e-9) continue;
        double f[4] = {t[3] / det, -t[1] / det, -t[2] / det, t[0] / det}, tx = c->xform2[i][0], ty = c->xform2[i][1];
        bool plain = t[0] == 1.0f && t[3] == 1.0f && t[1] == 0.0f && t[2] == 0.0f && tx == 0.0 && ty == 0.0;
        if (!plain) OP(b, "cm", f[0], f[1], f[2], f[3], tx, ty);
        round_box(b, r[0], r[1], r[2] - r[0], r[3] - r[1], c->radii[i]);
        put(b, "W n\n");
        if (!plain) OP(b, "cm", t[0], t[1], t[2], t[3], -(t[0] * tx + t[2] * ty), -(t[1] * tx + t[3] * ty));
    }
    memcpy(pdf->clip, q->clip, sizeof(pdf->clip));
    pdf->chain = chain;
    pdf->clipped = true;
}

/* ---- Pictures ---- */

/* An image of straight RGBA pixels, or premultiplied ones, as an object. Returns its number for `Do`. */
static int picture(KuiPdf *pdf, const unsigned char *rgba, int w, int h, bool premultiplied) {
    size_t count = (size_t)w * (size_t)h;
    int size[2] = {w, h};
    uint64_t key = kui_hash_block(kui_hash_block(1469598103934665603ull, size, sizeof(size)), rgba, count * 4);
    for (int i = 0; i < pdf->picture_count; i++) if (pdf->pictures[i].key == key) return i;
    if (!make_room((void **)&pdf->pictures, &pdf->picture_room, pdf->picture_count + 1, sizeof(Picture))) { pdf->failed = true; return -1; }
    unsigned char *rgb = malloc(count * 4);
    if (rgb == NULL) { pdf->failed = true; return -1; }
    unsigned char *alpha = rgb + count * 3;
    bool solid = true;
    for (size_t i = 0; i < count; i++) {
        unsigned a = rgba[i * 4 + 3];
        for (int c = 0; c < 3; c++) {
            unsigned v = rgba[i * 4 + (size_t)c];
            rgb[i * 3 + (size_t)c] = (unsigned char)(premultiplied && a > 0 ? SDL_min(255u, (v * 255u + a / 2) / a) : v);
        }
        alpha[i] = (unsigned char)a;
        if (a != 255) solid = false;
    }
    char entries[256];
    int mask = 0;
    if (!solid) {
        snprintf(entries, sizeof(entries), "/Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /DeviceGray /BitsPerComponent 8", w, h);
        mask = stream(pdf, 0, entries, alpha, count);
    }
    int used = snprintf(entries, sizeof(entries), "/Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /DeviceRGB /BitsPerComponent 8 /Interpolate true", w, h);
    if (mask > 0) snprintf(entries + used, sizeof(entries) - (size_t)used, " /SMask %d 0 R", mask);
    int object = stream(pdf, 0, entries, rgb, count * 3);
    free(rgb);
    pdf->pictures[pdf->picture_count] = (Picture){key, object};
    return pdf->picture_count++;
}

/* Places picture `id` over a box. A picture's own space has its origin at the bottom left. */
static void place(KuiPdf *pdf, int id, double x, double y, double w, double h) {
    if (id < 0) return;
    Buffer *b = &pdf->page;
    put(b, "q\n");
    OP(b, "cm", w, 0, 0, -h, x, y + h);
    put(b, "/P%d Do\nQ\n", id);
}

/* Draws one quad to pixels with the software renderer, for what PDF has no operator for. */
static void as_picture(KuiAppRec *app, KuiPdf *pdf, const KuiQuad *q, double density) {
    int w = (int)ceil(q->w), h = (int)ceil(q->h);
    if (w <= 0 || h <= 0) return;
    while (density > 0.25 && (w * density > 4096.0 || h * density > 4096.0)) density *= 0.5;
    int pw = SDL_max(1, (int)ceil(w * density)), ph = SDL_max(1, (int)ceil(h * density));
    unsigned char *pixels = calloc((size_t)pw * (size_t)ph, 4);
    if (pixels == NULL) { pdf->failed = true; return; }
    KuiQuad alone = *q;
    alone.x = alone.y = 0.0f;
    alone.clip[0] = alone.clip[1] = 0.0f;
    alone.clip[2] = (float)w;
    alone.clip[3] = (float)h;
    alone.clip_chain = 0;
    memset(alone.xform, 0, sizeof(alone.xform));
    memset(alone.xform2, 0, sizeof(alone.xform2));
    alone.xform_w = 0.0f;
    /* The renderer scales the whole scene to its picture, and here the scene is this quad. */
    int width = app->width, height = app->height;
    app->width = w;
    app->height = h;
    kui_raster_quads(app, pixels, pw, ph, &alone, 1);
    app->width = width;
    app->height = height;
    int id = picture(pdf, pixels, pw, ph, true);
    free(pixels);
    color_state(pdf, (float[]){0, 0, 0, 1});
    place(pdf, id, q->x, q->y, w, h);
}

/* ---- Gradients ---- */

static int gradient_function(KuiPdf *pdf, const KuiQuad *q) {
    double at[4] = {0.0, q->u1, q->v1, 1.0};
    const float *stops[4] = {q->color, q->points, q->border, q->color2};
    int used[4], count = 0;
    bool third = q->u1 > 0.0f && q->u1 < 1.0f, fourth = third && q->v1 > q->u1 && q->v1 < 1.0f;
    used[count++] = 0;
    if (third) used[count++] = 1;
    if (fourth) used[count++] = 2;
    used[count++] = 3;
    int id = reserve_object(pdf);
    begin_object(pdf, id);
    Buffer *b = &pdf->file;
    put(b, "<</FunctionType 3 /Domain [0 1] /Bounds [");
    for (int i = 1; i + 1 < count; i++) number(b, at[used[i]]);
    put(b, "] /Encode [");
    for (int i = 0; i + 1 < count; i++) put(b, "0 1 ");
    put(b, "] /Functions [");
    for (int i = 0; i + 1 < count; i++) {
        put(b, "<</FunctionType 2 /Domain [0 1] /N 1 /C0 [");
        for (int c = 0; c < 3; c++) number(b, stops[used[i]][c]);
        put(b, "] /C1 [");
        for (int c = 0; c < 3; c++) number(b, stops[used[i + 1]][c]);
        put(b, "]>>");
    }
    put(b, "]>>");
    end_object(pdf);
    return id;
}

/* A linear or round gradient with one alpha throughout. Returns false when PDF has no words for it. */
static bool gradient(KuiPdf *pdf, const KuiQuad *q, double x, double y, double w, double h) {
    bool third = q->u1 > 0.0f && q->u1 < 1.0f, fourth = third && q->v1 > q->u1 && q->v1 < 1.0f;
    float alpha = q->color[3];
    if (fabsf(q->color2[3] - alpha) > 0.002f || (third && fabsf(q->points[3] - alpha) > 0.002f) ||
        (fourth && fabsf(q->border[3] - alpha) > 0.002f)) return false;
    if (q->points[6] <= 0.0f && q->points[7] > 0.0f) return false;
    if (q->kind == 2 && (q->softness >= 9.5f || q->points[6] > 0.0f)) return false;
    if (!make_room((void **)&pdf->shadings, &pdf->shading_room, pdf->shading_count + 1, sizeof(int))) return false;
    double from[2], to[2], radius = 0.0;
    if (q->kind == 1) {
        double vx = q->gradient[0] / w, vy = q->gradient[1] / h, length = vx * vx + vy * vy;
        if (length < 1e-12) return false;
        double cx = x + w * 0.5, cy = y + h * 0.5;
        from[0] = cx - vx / length * 0.5; from[1] = cy - vy / length * 0.5;
        to[0] = cx + vx / length * 0.5; to[1] = cy + vy / length * 0.5;
    } else {
        double cx = q->gradient[0] * w, cy = q->gradient[1] * h;
        double corner[4] = {hypot(cx, cy), hypot(w - cx, h - cy), hypot(cx, h - cy), hypot(w - cx, cy)};
        switch ((int)q->softness % 10) {
        case 1: radius = fmin(fmin(cx, w - cx), fmin(cy, h - cy)); break;
        case 2: radius = fmin(fmin(corner[0], corner[1]), fmin(corner[2], corner[3])); break;
        case 3: radius = fmax(fmax(cx, w - cx), fmax(cy, h - cy)); break;
        default: radius = fmax(fmax(corner[0], corner[1]), fmax(corner[2], corner[3])); break;
        }
        from[0] = to[0] = x + cx;
        from[1] = to[1] = y + cy;
    }
    int function = gradient_function(pdf, q), id = reserve_object(pdf);
    begin_object(pdf, id);
    Buffer *f = &pdf->file;
    put(f, "<</ShadingType %d /ColorSpace /DeviceRGB /Extend [true true] /Function %d 0 R /Coords [", q->kind == 1 ? 2 : 3, function);
    number(f, from[0]); number(f, from[1]);
    if (q->kind == 2) number(f, 0.0);
    number(f, to[0]); number(f, to[1]);
    if (q->kind == 2) number(f, fmax(radius, 0.001));
    put(f, "]>>");
    end_object(pdf);
    pdf->shadings[pdf->shading_count] = id;
    color_state(pdf, (float[]){0, 0, 0, alpha});
    Buffer *b = &pdf->page;
    put(b, "q\n");
    if (q->points[6] > 0.0f) oval_box(b, x, y, w, h, q->points[6], q->points[7]);
    else round_box(b, x, y, w, h, q->radii);
    put(b, "W n /S%d sh\nQ\n", pdf->shading_count++);
    return true;
}

/* ---- Quads ---- */

static void draw_image(KuiAppRec *app, KuiPdf *pdf, const KuiQuad *q) {
    const KuiSoftImage *image = (const KuiSoftImage *)q->texture;
    if (image == NULL || image->rgba == NULL) return;
    double du = q->u1 - q->u0, dv = q->v1 - q->v0;
    bool plain = q->softness < 0.5f && q->points[2] < 0.5f && q->points[3] < 0.5f && q->mask[5] <= 0.0f &&
                 q->color[0] > 0.998f && q->color[1] > 0.998f && q->color[2] > 0.998f && du > 1e-6 && dv > 1e-6 &&
                 q->u0 > -1e-4f && q->v0 > -1e-4f && q->u1 < 1.0001f && q->v1 < 1.0001f;
    if (!plain) { as_picture(app, pdf, q, app->render_scale); return; }
    int id = picture(pdf, image->rgba, image->width, image->height, false);
    color_state(pdf, (float[]){0, 0, 0, q->color[3]});
    Buffer *b = &pdf->page;
    put(b, "q\n");
    if (q->points[0] > 0.0f) oval_box(b, q->x, q->y, q->w, q->h, q->points[0], q->points[1]);
    else round_box(b, q->x, q->y, q->w, q->h, q->radii);
    put(b, "W n\n");
    /* The quad may show part of the picture. */
    place(pdf, id, q->x - q->u0 / du * q->w, q->y - q->v0 / dv * q->h, q->w / du, q->h / dv);
    put(b, "Q\n");
}

static void draw_border(KuiPdf *pdf, const KuiQuad *q, double x, double y, double w, double h) {
    Buffer *b = &pdf->page;
    const float *a = q->points;
    int side = (int)q->softness;
    bool one_side = side >= 0 && side < 4 && a[0] > 0.0f && a[1] > 0.0f && a[2] > 0.0f && a[3] > 0.0f;
    color_state(pdf, q->color);
    if (one_side) {
        /* The wedge between the diagonals of its two corners. */
        double reach = fmin(w / (a[0] + a[2]), h / (a[1] + a[3]));
        double l = a[0] * reach, t = a[1] * reach, r = a[2] * reach, d = a[3] * reach;
        double corners[4][8] = {
            {x, y, x + l, y + t, x + l, y + h - d, x, y + h},
            {x, y, x + w, y, x + w - r, y + t, x + l, y + t},
            {x + w, y, x + w, y + h, x + w - r, y + h - d, x + w - r, y + t},
            {x, y + h, x + l, y + h - d, x + w - r, y + h - d, x + w, y + h}};
        put(b, "q\n");
        for (int i = 0; i < 4; i++) numbers(b, &corners[side][i * 2], 2, i == 0 ? "m" : "l");
        put(b, "h W n\n");
    }
    bool oval = q->points[6] > 0.0f && q->points[7] > 0.0f;
    double wl = fmax(q->border[0], 0.0), wt = fmax(q->border[1], 0.0), wr = fmax(q->border[2], 0.0), wb = fmax(q->border[3], 0.0);
    double rx[4], ry[4];
    if (oval) oval_box(b, x, y, w, h, q->points[6], q->points[7]);
    else round_box(b, x, y, w, h, q->radii);
    for (int i = 0; i < 4; i++) {
        double r = fmin(fmax(q->radii[i], 0.0), fmin(w, h) * 0.5);
        rx[i] = fmax((oval ? q->points[6] : r) - (i % 2 == 0 ? wl : wr), 0.0);
        ry[i] = fmax((oval ? q->points[7] : r) - (i < 2 ? wt : wb), 0.0);
        if (rx[i] <= 0.0 || ry[i] <= 0.0) rx[i] = ry[i] = 0.0;
    }
    if (w - wl - wr > 0.0 && h - wt - wb > 0.0) rounded(b, x + wl, y + wt, w - wl - wr, h - wt - wb, rx, ry);
    put(b, "f*\n%s", one_side ? "Q\n" : "");
}

static void draw_shape(KuiAppRec *app, KuiPdf *pdf, const KuiQuad *q) {
    Buffer *b = &pdf->page;
    const float *start = app->shape_data + (int)q->points[0], *end = start + (int)q->points[1];
    for (int pass = 0; pass < 2; pass++) {
        const float *color = pass == 0 ? q->color : q->color2;
        if (color[3] <= 0.0f || (pass == 1 && q->softness <= 0.0f)) continue;
        color_state(pdf, color);
        if (pass == 1) { OP(b, "w", q->softness); put(b, "1 j\n"); }
        for (const float *p = start; p < end; p += 2 + (int)p[0] * 2) {
            int count = (int)p[0];
            const float *at = p + 2;
            OP(b, "m", q->x + at[0], q->y + at[1]);
            for (int i = 1; i + 2 < count; i += 3) {
                const float *c = at + i * 2;
                OP(b, "c", q->x + c[0], q->y + c[1], q->x + c[2], q->y + c[3], q->x + c[4], q->y + c[5]);
            }
            if (p[1] != 0.0f) put(b, "h\n");
        }
        put(b, pass == 0 ? "f\n" : "S\n");
    }
}

/* The picture of a colour glyph, from the glyph atlas. */
static void draw_emoji(KuiAppRec *app, KuiPdf *pdf, const KuiQuad *q) {
    int x0 = (int)lroundf(q->u0 * (float)app->atlas_width), y0 = (int)lroundf(q->v0 * (float)app->atlas_height);
    int x1 = (int)lroundf(q->u1 * (float)app->atlas_width), y1 = (int)lroundf(q->v1 * (float)app->atlas_height);
    int w = x1 - x0, h = y1 - y0;
    if (app->atlas_pixels == NULL || w <= 0 || h <= 0 || x0 < 0 || y0 < 0 || x1 > app->atlas_width || y1 > app->atlas_height) return;
    unsigned char *pixels = malloc((size_t)w * (size_t)h * 4);
    if (pixels == NULL) { pdf->failed = true; return; }
    for (int y = 0; y < h; y++)
        memcpy(pixels + (size_t)y * (size_t)w * 4, app->atlas_pixels + ((size_t)(y0 + y) * (size_t)app->atlas_width + (size_t)x0) * 4, (size_t)w * 4);
    int id = picture(pdf, pixels, w, h, false);
    free(pixels);
    color_state(pdf, (float[]){0, 0, 0, q->color[3]});
    place(pdf, id, q->x, q->y, q->w, q->h);
}

/* A mark that belongs to the letter before it, such as a dot in Arabic, has no text of its own. Every reader
 * would show some other letter for it, so it is drawn as a shape. */
static bool is_mark(const Glyph *glyph) { return glyph->text[0] == '\0' && glyph->outline.size > 0; }

static void draw_mark(Buffer *b, const Glyph *mark, double size, double x, double y) {
    put(b, "q\n");
    OP(b, "cm", size / 1000.0, 0, 0, -size / 1000.0, x, y);
    put_bytes(b, mark->outline.data, mark->outline.size);
    put(b, "f\nQ\n");
}

/* Glyphs of one font on one baseline go into one string, so a reader finds the words. Returns how many quads it took. */
static int draw_text(KuiPdf *pdf, const KuiQuad *quads, int count) {
    const KuiQuad *q = quads;
    Buffer *b = &pdf->page;
    float half = q->points[4] > 0.0f && q->u1 > q->u0 ? q->points[4] * q->w / (q->u1 - q->u0) : 0.0f;
    double size = q->border[3], x = q->x + half + q->border[1], y = q->y + half + q->border[2];
    int font = ((int)q->border[0] - 1) / FONT_GLYPHS;
    color_state(pdf, q->color);
    if (half > 0.0f) { OP(b, "w", half * 2.0f); put(b, "1 j\n"); }
    put(b, "BT /F%d ", font);
    number(b, size);
    put(b, "Tf %d Tr\n", half > 0.0f ? 1 : 0);
    OP(b, "Tm", 1, 0, 0, -1, x, y);
    put(b, "[<");
    double pen = x;
    bool marks = false;
    int i = 0;
    for (; i < count; i++) {
        const KuiQuad *g = &quads[i];
        if (g->kind != 6 || g->border[0] < 0.5f || ((int)g->border[0] - 1) / FONT_GLYPHS != font || g->border[3] != q->border[3] ||
            g->clip_chain != q->clip_chain || memcmp(g->clip, q->clip, sizeof(g->clip)) != 0 ||
            memcmp(g->color, q->color, sizeof(g->color)) != 0 || memcmp(g->xform, q->xform, sizeof(g->xform)) != 0 ||
            memcmp(g->xform2, q->xform2, sizeof(g->xform2)) != 0 || g->points[3] > 0.5f || (g->points[4] > 0.0f) != (half > 0.0f)) break;
        double at = g->x + half + g->border[1];
        if (fabs(g->y + half + g->border[2] - y) > 0.01) break;
        const Glyph *glyph = &pdf->glyphs[(int)g->border[0] - 1];
        if (half <= 0.0f && is_mark(glyph)) { marks = true; continue; }
        double off = (at - pen) / size * 1000.0;
        if (fabs(off) > 0.5) {
            put(b, ">");
            number(b, -off);
            put(b, "<");
        }
        put(b, "%02X", ((int)g->border[0] - 1) % FONT_GLYPHS + 1);
        pen = at + glyph->width / 1000.0 * size;
    }
    put(b, ">] TJ ET\n");
    for (int m = 0; marks && m < i; m++) {
        const KuiQuad *g = &quads[m];
        const Glyph *mark = &pdf->glyphs[(int)g->border[0] - 1];
        if (is_mark(mark)) draw_mark(b, mark, size, g->x + g->border[1], g->y + g->border[2]);
    }
    return i > 0 ? i : 1;
}

static int draw_quad(KuiAppRec *app, KuiPdf *pdf, const KuiQuad *q, int count) {
    if (q->kind > 12 && q->kind != KUI_QUAD_SHAPE) return 1;
    if (q->clip[2] <= q->clip[0] || q->clip[3] <= q->clip[1] || (q->kind != KUI_QUAD_SHAPE && (q->w <= 0.0f || q->h <= 0.0f))) return 1;
    if (q->color[3] <= 0.0f && q->color2[3] <= 0.0f) return 1;
    use_clip(app, pdf, q);
    Buffer *b = &pdf->page;
    bool turned = q->xform[0] != 0.0f || q->xform[1] != 0.0f || q->xform[2] != 0.0f || q->xform[3] != 0.0f;
    if (turned) {
        put(b, "q\n");
        OP(b, "cm", q->xform[0], q->xform[1], q->xform[2], q->xform[3], q->xform2[0], q->xform2[1]);
    }
    int alpha = pdf->alpha;
    uint32_t color = pdf->color;
    bool colored = pdf->colored;
    double pad_x = q->kind < 5 ? q->points[4] : 0.0, pad_y = q->kind < 5 ? q->points[5] : 0.0;
    double x = q->x + pad_x, y = q->y + pad_y, w = q->w - 2.0 * pad_x, h = q->h - 2.0 * pad_y;
    bool masked = q->mask[0] != 0.0f || q->mask[1] != 0.0f || q->mask[5] > 0.0f;
    int took = 1;
    if (masked && q->kind != 6 && q->kind != KUI_QUAD_SHAPE) as_picture(app, pdf, q, app->render_scale);
    else switch (q->kind) {
    case 0:
        color_state(pdf, q->color);
        round_box(b, x, y, w, h, q->radii);
        put(b, "f\n");
        break;
    case 1: case 2:
        if (!gradient(pdf, q, x, y, w, h)) as_picture(app, pdf, q, 2.0);
        break;
    case 4: draw_border(pdf, q, x, y, w, h); break;
    case 5: draw_image(app, pdf, q); break;
    case 6:
        if (q->border[0] >= 0.5f && q->points[3] < 0.5f) took = draw_text(pdf, q, count);
        else if (q->points[2] > 0.5f) draw_emoji(app, pdf, q);
        else as_picture(app, pdf, q, app->render_scale);
        break;
    case 7:
        color_state(pdf, q->color);
        OP(b, "w", q->softness * 2.0f);
        put(b, "1 J\n");
        OP(b, "m", q->x + q->points[0], q->y + q->points[1]);
        OP(b, "l", q->x + q->points[2], q->y + q->points[3]);
        put(b, "S 0 J\n");
        break;
    case 8:
        color_state(pdf, q->color);
        for (int i = 0; i < 3; i++) OP(b, i == 0 ? "m" : "l", q->x + q->points[i * 2], q->y + q->points[i * 2 + 1]);
        put(b, "h f\n");
        break;
    case 11:
        color_state(pdf, q->color);
        oval_box(b, x, y, w, h, q->points[0], q->points[1]);
        put(b, "f\n");
        break;
    case 12: {
        double cx = q->x + q->w * 0.5, cy = q->y + q->h * 0.5;
        color_state(pdf, q->color);
        arc(b, cx, cy, q->points[1], q->points[2], q->points[3], "m");
        if (q->points[0] > 0.0f) arc(b, cx, cy, q->points[0], q->points[3], q->points[2], "l");
        else OP(b, "l", cx, cy);
        put(b, "h f\n");
        break;
    }
    case KUI_QUAD_SHAPE: draw_shape(app, pdf, q); break;
    default:
        /* A blur needs few pixels. */
        as_picture(app, pdf, q, q->kind == 3 || q->kind == 9 ? 1.5 : 3.0);
        break;
    }
    if (turned) {
        put(b, "Q\n");
        pdf->alpha = alpha;
        pdf->color = color;
        pdf->colored = colored;
    }
    return took;
}

/* ---- The public functions ---- */

static KuiPdf *pdf_of(KuiApp sheet, KuiAppRec **app) {
    *app = kui_internal_app(sheet);
    return *app != NULL ? (*app)->pdf : NULL;
}

bool kui_pdf_begin(KuiAppRec *app, const KuiAppRec *owner, const char *title) {
    if (owner->pdf != NULL) {
        app->pdf = owner->pdf;
        app->pdf_borrowed = true;
        return true;
    }
    KuiPdf *pdf = calloc(1, sizeof(*pdf));
    if (pdf == NULL) return false;
    pdf->title = SDL_strdup(title != NULL ? title : "");
    app->pdf = pdf;
    /* The second line marks the file as binary for programs that guess. */
    put(&pdf->file, "%%PDF-1.6\n%%\xE2\xE3\xCF\xD3\n");
    for (int i = 0; i < 3; i++) reserve_object(pdf);
    return !pdf->failed;
}

void kui_pdf_free(KuiAppRec *app) {
    KuiPdf *pdf = app->pdf;
    app->pdf = NULL;
    if (pdf == NULL || app->pdf_borrowed) return;
    for (int i = 0; i < pdf->glyph_count; i++) free(pdf->glyphs[i].outline.data);
    free(pdf->file.data);
    free(pdf->page.data);
    free(pdf->offsets);
    free(pdf->pages);
    free(pdf->glyphs);
    free(pdf->pictures);
    free(pdf->shadings);
    SDL_free(pdf->title);
    free(pdf);
}

static void end_page(KuiPdf *pdf) {
    if (!pdf->open) return;
    end_clip(pdf);
    pdf->open = false;
    int content = stream(pdf, 0, "", pdf->page.data, pdf->page.size), id = reserve_object(pdf);
    if (pdf->page.failed || !make_room((void **)&pdf->pages, &pdf->page_room, pdf->page_count + 1, sizeof(int))) { pdf->failed = true; return; }
    begin_object(pdf, id);
    put(&pdf->file, "<</Type /Page /Parent 2 0 R /Resources 3 0 R /Contents %d 0 R /MediaBox [0 0 ", content);
    number(&pdf->file, pdf->width * POINTS);
    number(&pdf->file, pdf->height * POINTS);
    put(&pdf->file, "] /Group <</S /Transparency /CS /DeviceRGB>>>>");
    end_object(pdf);
    pdf->pages[pdf->page_count++] = id;
    pdf->page.size = 0;
}

bool kui_sheet_page(KuiApp sheet, double width, double height) {
    KuiAppRec *app;
    KuiPdf *pdf = pdf_of(sheet, &app);
    if (pdf == NULL || pdf->saved || !(width > 0.0) || !(height > 0.0)) return false;
    end_page(pdf);
    pdf->width = width;
    pdf->height = height;
    pdf->open = true;
    forget_state(pdf);
    /* From here on a unit is one of the scene, and y runs down the page. */
    OP(&pdf->page, "cm", POINTS, 0, 0, -POINTS, 0, height * POINTS);
    return !pdf->failed;
}

bool kui_sheet_draw(KuiApp sheet, double top, double bottom, double x, double y) {
    KuiAppRec *app;
    KuiPdf *pdf = pdf_of(sheet, &app);
    if (pdf == NULL || !pdf->open || !(bottom > top)) return false;
    app->sheet_top = top;
    app->sheet_bottom = bottom;
    int count = kui_render_collect(app);
    end_clip(pdf);
    put(&pdf->page, "q\n");
    OP(&pdf->page, "cm", 1, 0, 0, 1, x, y - top);
    for (int i = 0; i < count;) i += draw_quad(app, pdf, &app->quads[i], count - i);
    end_clip(pdf);
    put(&pdf->page, "Q\n");
    return !pdf->failed;
}

/* ---- Where a page ends ---- */

typedef struct { KuiAppRec *app; double top, cut, page; } Cut;

static bool draws_box(const KuiNodeRec *n) {
    return (n->style.fill & 0xFFu) != 0 || n->style.border[0] + n->style.border[1] + n->style.border[2] + n->style.border[3] > 0.0 || (n->style.gradient_a & 0xFFu) != 0;
}

/* Moves the cut above what it would go through. A paragraph is cut between two lines, a column between two of its
 * children, and everything else stays whole when it fits on a page. */
static bool spare(Cut *c, const KuiNodeRec *n) {
    double end = n->y + n->h;
    if (!n->used || n->hidden || n->h <= 0.0 || n->y >= c->cut - 0.5 || end <= c->cut + 0.5) return false;
    double to = n->y;
    if (n->kind == KUI_TEXT) {
        double line = kui_text_node_line_box(c->app, n), first = n->y + n->style.padding[1];
        double lines = line > 0.0 ? floor((c->cut - first + 0.5) / line) : 0.0;
        /* One line alone at the foot of a page goes to the next one with its paragraph. */
        if (lines >= 2.0) to = first + lines * line;
        if (to >= c->cut - 0.01) return false;
    } else {
        bool column = n->kind == KUI_COLUMN || n->kind == KUI_SCROLL || n->kind == KUI_BOX;
        bool parts = column && n->first_child >= 0;
        if (parts && !(draws_box(n) && n->h <= c->page * 0.35)) return false;
        if (n->h > c->page) return false;
    }
    if (to <= c->top + 0.5) return false;
    c->cut = to;
    return true;
}

static bool page_break(const KuiNodeRec *n) { return n->used && strcmp(n->role, KUI_PAGE_BREAK) == 0; }

double kui_sheet_cut(KuiApp sheet, double top, double height) {
    KuiAppRec *app = kui_internal_app(sheet);
    if (app == NULL || !(height > 0.0)) return top;
    Cut c = {app, top, top + height, height};
    for (int i = 0; i < app->node_count; i++) {
        const KuiNodeRec *n = &app->nodes[i];
        if (page_break(n) && n->y > top + 0.5 && n->y < c.cut) c.cut = n->y;
    }
    for (int again = 1, round = 0; again && round < 64; round++) {
        again = 0;
        for (int i = 0; i < app->node_count; i++) if (spare(&c, &app->nodes[i])) again = 1;
        /* A heading goes with what it announces. */
        for (int i = 0; i < app->node_count; i++) {
            const KuiNodeRec *head = &app->nodes[i];
            if (!head->used || strcmp(head->role, "heading") != 0 || head->y <= top + 0.5 || head->y + head->h > c.cut + 0.5) continue;
            bool followed = false, more = false;
            for (int k = 0; k < app->node_count && !followed; k++) {
                const KuiNodeRec *n = &app->nodes[k];
                if (!n->used || n->hidden || n->h <= 0.0 || n->first_child >= 0 || n == head || n->y < head->y + head->h - 0.5) continue;
                if (n->y < c.cut - 0.5 && n->kind != KUI_SPACER) followed = true;
                else more = true;
            }
            if (!followed && more) { c.cut = head->y; again = 1; }
        }
    }
    return c.cut;
}

/* ---- The file ---- */

static void font_objects(KuiPdf *pdf, int *fonts, int count) {
    for (int f = 0; f < count; f++) {
        int first = f * FONT_GLYPHS, last = SDL_min(first + FONT_GLYPHS, pdf->glyph_count);
        int procedures[FONT_GLYPHS] = {0};
        double box[4] = {0, 0, 1000, 1000};
        Buffer map = {0};
        put(&map, "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CMapName /Kui%d def\n/CMapType 2 def\n"
                  "1 begincodespacerange\n<00> <FF>\nendcodespacerange\n", f);
        for (int i = first; i < last; i++) {
            Glyph *g = &pdf->glyphs[i];
            if (g->same_as != i) continue;
            Buffer code = {0};
            bool empty = g->box[2] < g->box[0];
            OP(&code, "d1", g->width, 0, empty ? 0 : g->box[0], empty ? 0 : g->box[1], empty ? 0 : g->box[2], empty ? 0 : g->box[3]);
            if (!empty) {
                put_bytes(&code, g->outline.data, g->outline.size);
                put(&code, "f\n");
                for (int k = 0; k < 2; k++) {
                    box[k] = fmin(box[k], g->box[k]);
                    box[k + 2] = fmax(box[k + 2], g->box[k + 2]);
                }
            }
            procedures[i - first] = stream(pdf, 0, "", code.data, code.size);
            if (code.failed) pdf->failed = true;
            free(code.data);
            if (g->text[0] == '\0') continue;
            Buffer unicode = {0};
            text_string(&unicode, g->text);
            put(&map, "1 beginbfchar\n<%02X> <", i - first + 1);
            if (unicode.size > 6) put_bytes(&map, unicode.data + 5, unicode.size - 5);
            put(&map, "\nendbfchar\n");
            free(unicode.data);
        }
        put(&map, "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n");
        int unicode = stream(pdf, 0, "", map.data, map.size);
        if (map.failed) pdf->failed = true;
        free(map.data);
        fonts[f] = reserve_object(pdf);
        begin_object(pdf, fonts[f]);
        Buffer *b = &pdf->file;
        put(b, "<</Type /Font /Subtype /Type3 /FontMatrix [0.001 0 0 0.001 0 0] /Resources <<>> /ToUnicode %d 0 R /FontBBox [", unicode);
        for (int i = 0; i < 4; i++) number(b, box[i]);
        put(b, "] /FirstChar 1 /LastChar %d /Widths [", last - first);
        for (int i = first; i < last; i++) number(b, pdf->glyphs[i].width);
        put(b, "] /Encoding <</Type /Encoding /Differences [1");
        for (int i = first; i < last; i++) put(b, " /g%d", pdf->glyphs[i].same_as == i ? i - first + 1 : 0);
        put(b, "]>> /CharProcs <<");
        for (int i = first; i < last; i++) if (procedures[i - first] > 0) put(b, "/g%d %d 0 R ", i - first + 1, procedures[i - first]);
        put(b, ">>>>");
        end_object(pdf);
    }
}

int kui_sheet_pages(KuiApp sheet) {
    KuiAppRec *app;
    KuiPdf *pdf = pdf_of(sheet, &app);
    return pdf != NULL ? pdf->page_count + (pdf->open ? 1 : 0) : 0;
}

/* Writes what comes after the pages. The file is complete then, and takes no more. */
static bool finish_file(KuiPdf *pdf) {
    if (pdf == NULL || pdf->saved) return false;
    end_page(pdf);
    pdf->saved = true;
    if (pdf->page_count == 0 || pdf->failed) return false;
    int font_count = (pdf->glyph_count + FONT_GLYPHS - 1) / FONT_GLYPHS;
    int *fonts = calloc((size_t)font_count + 1, sizeof(int));
    if (fonts == NULL) return false;
    font_objects(pdf, fonts, font_count);
    Buffer *b = &pdf->file;
    int info = reserve_object(pdf);
    begin_object(pdf, info);
    put(b, "<</Producer (Kestrel UI) /Title ");
    text_string(b, pdf->title);
    put(b, ">>");
    end_object(pdf);
    begin_object(pdf, 1);
    put(b, "<</Type /Catalog /Pages 2 0 R /ViewerPreferences <</DisplayDocTitle true>>>>");
    end_object(pdf);
    begin_object(pdf, 2);
    put(b, "<</Type /Pages /Count %d /Kids [", pdf->page_count);
    for (int i = 0; i < pdf->page_count; i++) put(b, "%d 0 R ", pdf->pages[i]);
    put(b, "]>>");
    end_object(pdf);
    begin_object(pdf, 3);
    put(b, "<</Font <<");
    for (int i = 0; i < font_count; i++) put(b, "/F%d %d 0 R ", i, fonts[i]);
    put(b, ">> /XObject <<");
    for (int i = 0; i < pdf->picture_count; i++) put(b, "/P%d %d 0 R ", i, pdf->pictures[i].object);
    put(b, ">> /Shading <<");
    for (int i = 0; i < pdf->shading_count; i++) put(b, "/S%d %d 0 R ", i, pdf->shadings[i]);
    put(b, ">> /ExtGState <<");
    for (int i = 0; i < 256; i++) {
        if (!pdf->alphas[i]) continue;
        put(b, "/A%d <</ca ", i);
        number(b, i / 255.0);
        put(b, "/CA ");
        number(b, i / 255.0);
        put(b, ">> ");
    }
    put(b, ">>>>");
    end_object(pdf);
    free(fonts);
    size_t table = b->size;
    put(b, "xref\n0 %d\n0000000000 65535 f \n", pdf->objects + 1);
    for (int i = 1; i <= pdf->objects; i++) put(b, "%010zu 00000 n \n", pdf->offsets[i]);
    put(b, "trailer\n<</Size %d /Root 1 0 R /Info %d 0 R>>\nstartxref\n%zu\n%%%%EOF\n", pdf->objects + 1, info, table);
    return !b->failed && !pdf->failed;
}

bool kui_sheet_save(KuiApp sheet, const char *path) {
    KuiAppRec *app;
    KuiPdf *pdf = pdf_of(sheet, &app);
    return path != NULL && path[0] != '\0' && finish_file(pdf) && SDL_SaveFile(path, pdf->file.data, pdf->file.size);
}

bool kui_sheet_print(KuiApp sheet, KuiApp window) {
    KuiAppRec *app, *asking = kui_internal_app(window);
    KuiPdf *pdf = pdf_of(sheet, &app);
    if (asking == NULL || !finish_file(pdf)) return false;
    KuiPrintJob job = {pdf->title, pdf->page_count, pdf->width * POINTS, pdf->height * POINTS, pdf->file.data, pdf->file.size};
    return kui_print(asking, &job);
}
