/* Pages of a sheet: where they end, and a PDF file that a strict reader takes. The file is read back here
 * by the offsets in its own table, as a reader does. */
#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(value) do { if (!(value)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #value); failures++; } } while (0)

/* The packed parts of the file are opened with another program than the one that wrote them. */
static char *unpacked(const char *data, int size, int *length) {
    size_t capacity = (size_t)size * 64 + 4096, written = 0;
    char *out = malloc(capacity);
    *length = 0;
    if (!kui_unpack(data, (size_t)size, out, capacity, &written)) {
        free(out);
        return NULL;
    }
    *length = (int)written;
    return out;
}

static KuiNode words(KuiApp app, KuiNode parent, const char *key, const char *value, double size) {
    KuiNode node = kui_node(app, KUI_TEXT, parent, key);
    kui_node_text(app, node, value);
    kui_node_f32(app, node, KUI_PROP_FONT_SIZE, size);
    kui_node_color(app, node, KUI_PROP_TEXT_COLOR, 0x102030FF);
    return node;
}

static KuiNode part(KuiApp app, KuiNode parent, const char *key, double height, uint32_t fill) {
    KuiNode node = kui_node(app, KUI_BOX, parent, key);
    kui_node_f32(app, node, KUI_PROP_WIDTH, 200);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, height);
    kui_node_color(app, node, KUI_PROP_FILL, fill);
    return node;
}

static void begin(KuiApp sheet, KuiNode *column) {
    kui_frame_begin(sheet);
    KuiNode root = kui_node(sheet, KUI_COLUMN, 0, "root");
    *column = kui_node(sheet, KUI_COLUMN, root, "content");
}

static bool near(double a, double b) { return fabs(a - b) < 0.6; }

static void cuts(KuiApp owner) {
    KuiApp sheet = kui_sheet_open(owner, "Cuts", 400, 300);
    CHECK(sheet != 0);
    KuiNode column;
    begin(sheet, &column);
    char key[16];
    for (int i = 0; i < 10; i++) {
        snprintf(key, sizeof(key), "row%d", i);
        part(sheet, column, key, 70, 0x336699FF);
    }
    kui_frame_end(sheet);
    /* Four rows of 70 fit into 300, and the fifth would be cut through. */
    CHECK(near(kui_sheet_cut(sheet, 0, 300), 280));
    CHECK(near(kui_sheet_cut(sheet, 280, 300), 560));
    /* Nothing is left to cut through, so the page takes its whole height. */
    CHECK(kui_sheet_cut(sheet, 560, 300) >= 700);

    begin(sheet, &column);
    part(sheet, column, "one", 100, 0x336699FF);
    kui_node_role(sheet, kui_node(sheet, KUI_BOX, column, "break"), KUI_PAGE_BREAK);
    part(sheet, column, "two", 100, 0x336699FF);
    kui_frame_end(sheet);
    CHECK(near(kui_sheet_cut(sheet, 0, 300), 100));
    CHECK(kui_sheet_cut(sheet, 100, 300) >= 200);

    begin(sheet, &column);
    part(sheet, column, "before", 250, 0x336699FF);
    kui_node_role(sheet, words(sheet, column, "title", "Results", 20), "heading");
    part(sheet, column, "after", 100, 0x336699FF);
    kui_frame_end(sheet);
    /* The heading fits, but it would stand alone at the foot of the page. */
    CHECK(near(kui_sheet_cut(sheet, 0, 300), 250));

    begin(sheet, &column);
    part(sheet, column, "tall", 900, 0x336699FF);
    kui_frame_end(sheet);
    /* What is taller than a page has to be cut. */
    CHECK(near(kui_sheet_cut(sheet, 0, 300), 300));
    kui_app_destroy(sheet);
}

static void a_paragraph_is_cut_between_lines(KuiApp owner) {
    KuiApp sheet = kui_sheet_open(owner, "Lines", 200, 100);
    KuiNode column;
    begin(sheet, &column);
    KuiNode text = words(sheet, column, "text", "one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine\nten", 16);
    kui_frame_end(sheet);
    double line = kui_node_h(sheet, text) / 10.0, cut = kui_sheet_cut(sheet, 0, 100);
    CHECK(line > 10 && line < 40);
    CHECK(cut > 100 - line - 0.6 && cut <= 100.6);
    CHECK(fabs(cut / line - round(cut / line)) < 0.05);
    kui_app_destroy(sheet);
}

static const char *find(const char *data, size_t size, const char *what) {
    size_t length = strlen(what);
    for (size_t i = 0; i + length <= size; i++) if (memcmp(data + i, what, length) == 0) return data + i;
    return NULL;
}

/* Reads every object through the table at the end of the file. Returns the text of all streams in one piece. */
static char *read_file(const char *data, size_t size, int *objects) {
    const char *end = data + size;
    CHECK(size > 100 && memcmp(data, "%PDF-1.", 7) == 0 && memcmp(end - 6, "%%EOF\n", 6) == 0);
    const char *start = find(data, size, "startxref\n");
    CHECK(start != NULL);
    if (start == NULL) return NULL;
    size_t table = strtoul(start + 10, NULL, 10);
    CHECK(table < size && memcmp(data + table, "xref\n0 ", 7) == 0);
    char *next = NULL, *all = calloc(1, 1);
    int count = (int)strtol(data + table + 7, &next, 10);
    const char *line = next + 1;
    size_t length = 0;
    for (int i = 1; i < count; i++) {
        size_t at = strtoul(line + 20 * i, NULL, 10);
        char expected[32];
        snprintf(expected, sizeof(expected), "%d 0 obj", i);
        CHECK(at < size && memcmp(data + at, expected, strlen(expected)) == 0);
        const char *close = find(data + at, size - at, "endobj"), *body = find(data + at, size - at, "stream\n");
        CHECK(close != NULL);
        if (close == NULL || body == NULL || body > close || find(data + at, (size_t)(close - data) - at, "/Subtype /Image") != NULL) continue;
        const char *stated = find(data + at, (size_t)(close - data) - at, "/Length ");
        CHECK(stated != NULL);
        int packed = stated != NULL ? atoi(stated + 8) : 0, got = 0;
        CHECK(memcmp(body + 7 + packed, "\nendstream", 10) == 0);
        char *plain = unpacked(body + 7, packed, &got);
        CHECK(plain != NULL);
        all = realloc(all, length + (size_t)got + 1);
        if (plain != NULL) memcpy(all + length, plain, (size_t)got);
        length += (size_t)got;
        all[length] = '\0';
        free(plain);
    }
    *objects = count - 1;
    return all;
}

static void a_reader_takes_the_file(KuiApp owner) {
    KuiApp sheet = kui_sheet_open(owner, "Gr\xc3\xb6\xc3\x9f" "e (7)", 400, 300);
    /* The header is a scene of its own on the same pages. */
    KuiApp edge = kui_sheet_open(sheet, "", 400, 300);
    KuiNode column;
    CHECK(!kui_sheet_draw(sheet, 0, 10, 0, 0));
    for (int page = 1; page <= 2; page++) {
        char number[32];
        begin(sheet, &column);
        words(sheet, column, "a", "Latin e, Cyrillic \xd0\xb5", 16);
        KuiNode glass = part(sheet, column, "glass", 40, 0xFF000080);
        kui_node_f32(sheet, glass, KUI_PROP_RADIUS_TL, 12);
        kui_frame_end(sheet);
        begin(edge, &column);
        snprintf(number, sizeof(number), "Page %d", page);
        words(edge, column, "n", number, 10);
        kui_frame_end(edge);
        CHECK(kui_sheet_page(sheet, 500, 400));
        CHECK(kui_sheet_draw(sheet, 0, 300, 50, 50));
        CHECK(kui_sheet_draw(edge, 0, 20, 50, 20));
    }
    CHECK(kui_sheet_pages(sheet) == 2);
    const char *path = "test_pdf.pdf";
    CHECK(!kui_sheet_save(sheet, ""));
    CHECK(kui_sheet_save(sheet, path));
    CHECK(!kui_sheet_save(sheet, path));
    CHECK(!kui_sheet_page(sheet, 500, 400));
    kui_app_destroy(edge);
    kui_app_destroy(sheet);
    size_t size = 0;
    char *data = SDL_LoadFile(path, &size);
    CHECK(data != NULL);
    if (data == NULL) return;
    int objects = 0;
    char *text = read_file(data, size, &objects);
    CHECK(objects > 6);
    CHECK(find(data, size, "/Type /Pages /Count 2 ") != NULL);
    /* The title, as UTF-16. */
    CHECK(find(data, size, "<FEFF0047007200F600DF00650020002800370029>") != NULL);
    CHECK(text != NULL && strstr(text, "beginbfchar") != NULL);
    /* Both letters look alike and must stay apart when somebody copies them. */
    CHECK(text != NULL && strstr(text, " <0065>") != NULL && strstr(text, " <0435>") != NULL);
    CHECK(text != NULL && strstr(text, " TJ") != NULL);
    CHECK(find(data, size, "/ca 0.5") != NULL);
    free(text);
    SDL_free(data);
    SDL_RemovePath(path);
}

static void a_test_sees_what_was_printed(KuiApp owner) {
    KuiApp sheet = kui_sheet_open(owner, "Tickets", 100, 100);
    KuiNode column;
    /* No page, no print. */
    CHECK(!kui_sheet_print(sheet, owner));
    kui_app_destroy(sheet);
    sheet = kui_sheet_open(owner, "Tickets", 100, 100);
    begin(sheet, &column);
    part(sheet, column, "one", 50, 0x336699FF);
    kui_frame_end(sheet);
    CHECK(kui_sheet_page(sheet, 100, 100) && kui_sheet_draw(sheet, 0, 50, 0, 0));
    CHECK(kui_sheet_print(sheet, owner));
    CHECK(kui_shared_byte(owner, 0) == 'T' && kui_shared_byte(owner, 6) == 's' && kui_shared_byte(owner, 7) == 0);
    CHECK(kui_app_system_theme(sheet) == 1);
    kui_app_destroy(sheet);
}

int main(void) {
    KuiApp owner = kui_app_create("Owner", 200, 200, KUI_APP_HEADLESS);
    if (owner == 0) return 1;
    cuts(owner);
    a_paragraph_is_cut_between_lines(owner);
    a_reader_takes_the_file(owner);
    a_test_sees_what_was_printed(owner);
    CHECK(kui_sheet_open(0, "none", 10, 10) == 0);
    CHECK(!kui_sheet_page(owner, 10, 10));
    kui_app_destroy(owner);
    if (failures == 0) puts("pdf ok");
    return failures == 0 ? 0 : 1;
}
