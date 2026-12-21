/* Custom @font-face faces: the slot rules of kui_font_load, the family numbers that draw from
 * a slot, and the weight and italic handling a loaded face gets. */
#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef KUI_SOURCE_DIR
#define KUI_SOURCE_DIR "."
#endif

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void font_path(char *out, size_t size, const char *name) {
    snprintf(out, size, "%s/assets/fonts/%s", KUI_SOURCE_DIR, name);
}

/* The width of a one-line text node drawn in the given family and weight. */
static double measure(KuiAppRec *app, KuiNodeRec *node, int family, int weight) {
    node->style.font_family = family;
    node->style.font_weight = weight;
    double width = 0.0, height = 0.0;
    kui_text_measure_node_width(app, node, 0, &width, &height);
    return width;
}

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    if (app == NULL) return 1;
    app->node_capacity = KUI_MAX_NODES;
    app->nodes = calloc((size_t)app->node_capacity, sizeof(KuiNodeRec));
    if (app->nodes == NULL || !kui_text_init_fonts(app)) return 1;

    char mono[1024], inter[1024];
    font_path(mono, sizeof(mono), "JetBrainsMono-Regular.ttf");
    font_path(inter, sizeof(inter), "InterVariable.ttf");
    const char *missing = "/nonexistent/brand.ttf";

    /* Slots 17 to 39 take a file. The built-in slots and the slots past the end do not. */
    CHECK(!kui_text_font_load(app, 16, mono, 400, false));
    CHECK(!kui_text_font_load(app, KUI_FACE_COUNT, mono, 400, false));
    CHECK(!kui_text_font_load(app, 17, missing, 400, false));
    CHECK(app->faces[17] == NULL);

    /* A custom family whose file has not loaded draws from the sans face. */
    CHECK(kui_family_face(app, KUI_FONT_FAMILY_CUSTOM + 17) == 6);
    CHECK(kui_text_font_load(app, 17, mono, 400, false));
    CHECK(kui_family_face(app, KUI_FONT_FAMILY_CUSTOM + 17) == 17);
    CHECK(kui_family_face(app, KUI_FONT_FAMILY_CUSTOM + 18) == 6);
    CHECK(kui_family_face(app, 1) == 5);
    /* Family 7 draws the bundled display face, Lexend Deca, found from the source folder. */
    CHECK(app->faces[KUI_FACE_DISPLAY] != NULL);
    CHECK(kui_family_face(app, 7) == KUI_FACE_DISPLAY);
    CHECK(strcmp(app->faces[KUI_FACE_DISPLAY]->family_name, "Lexend Deca") == 0);
    CHECK(kui_family_face(app, 0) == 0);

    /* JetBrains Mono advances 0.6 em, so ten characters at 20 px measure 120 px. */
    KuiNodeRec node = {0};
    node.kind = KUI_TEXT;
    node.w = 800;
    node.h = 80;
    node.style.font_size = 20;
    strcpy(node.text, "abcdefghij");
    double custom = measure(app, &node, KUI_FONT_FAMILY_CUSTOM + 17, 400);
    double sans = measure(app, &node, 3, 400);
    CHECK(fabs(custom - 120.0) < 1.0);
    if (getenv("KUI_TEST_VERBOSE")) fprintf(stderr, "custom %.2f sans %.2f\n", custom, sans);
    /* Any proportional sans (Arial, Helvetica, Liberation Sans, DejaVu Sans) is clearly narrower. */
    CHECK(sans < custom - 10.0);

    /* A static face declared bold is not thinned at a lighter request. The rest of a heavier request
     * is synthetic bold, as it is for a regular face. */
    CHECK(kui_text_font_load(app, 18, mono, 700, false));
    measure(app, &node, KUI_FONT_FAMILY_CUSTOM + 18, 400);
    CHECK(app->face_embolden[18] == 0.0f);
    measure(app, &node, KUI_FONT_FAMILY_CUSTOM + 18, 900);
    CHECK(app->face_embolden[18] > 0.0f);
    measure(app, &node, KUI_FONT_FAMILY_CUSTOM + 17, 700);
    CHECK(app->face_embolden[17] > 0.0f);

    /* A variable face takes its weight from the axis, so it is not emboldened. */
    CHECK(kui_text_font_load(app, 19, inter, 100, false));
    CHECK(app->face_declared_weight[19] == 100);
    double light = measure(app, &node, KUI_FONT_FAMILY_CUSTOM + 19, 100);
    double heavy = measure(app, &node, KUI_FONT_FAMILY_CUSTOM + 19, 700);
    CHECK(heavy > light);
    CHECK(app->face_embolden[19] == 0.0f);

    /* An italic face is recorded, so the engine does not shear it again. A weight of 0 means 400. */
    CHECK(kui_text_font_load(app, 20, mono, 0, true));
    CHECK(app->face_italic[20] && app->face_declared_weight[20] == 400);
    CHECK(kui_family_face_for(app, KUI_FONT_FAMILY_CUSTOM + 20, 1) == 20);
    CHECK(app->face_italic[9] && app->face_italic[10] && !app->face_italic[17]);

    /* Reloading a slot replaces its face, so the family measures the new file's advances. */
    CHECK(kui_text_font_load(app, 17, inter, 400, false));
    double reloaded = measure(app, &node, KUI_FONT_FAMILY_CUSTOM + 17, 400);
    CHECK(fabs(reloaded - custom) > 1.0);

    kui_text_shutdown(app);
    free(app->nodes);
    free(app);
    printf("custom font tests: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
