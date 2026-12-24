#include "drawing_check.h"

#define FAR 400.0

/* A 200 by 160 card at (x, 20) turned about its own middle, seen from FAR points away. */
static KuiNode card(KuiApp app, KuiNode root, const char *key, double x, double turn_y, double turn_x) {
    char inner[32];
    snprintf(inner, sizeof(inner), "%s-turn", key);
    KuiNode view = at(app, KUI_BOX, root, key, x, 20, 200, 160);
    kui_node_f32(app, view, KUI_PROP_PERSPECTIVE, FAR);
    KuiNode turned = at(app, KUI_BOX, view, inner, 0, 0, 200, 160);
    kui_node_f32(app, turned, KUI_PROP_ROTATE_Y, turn_y);
    if (turn_x != 0) kui_node_f32(app, turned, KUI_PROP_ROTATE_X, turn_x);
    return turned;
}

/* Where a point of the card lands, by CSS's own arithmetic: rotateY, then the divide. */
static double lands(double from_middle, double turn) {
    return from_middle * cos(turn) / (1 + from_middle * sin(turn) / FAR);
}

static void edges(SDL_Surface *s, int y, int x0, int x1, double *left, double *right) {
    *left = x1, *right = x0;
    for (int x = x0; x < x1; x++) if (channel(s, x, y, 0) < 128) {
        *left = fmin(*left, x);
        *right = fmax(*right, x + 1);
    }
}

int main(void) {
    SDL_setenv_unsafe("KUI_HEADLESS", "1", 1);
    SDL_setenv_unsafe("KUI_SCALE", "1", 1);
    const double turn = 25 * M_PI / 180, places[4] = {10, 230, 450, 890};
    KuiApp app = kui_app_create("tilt", 1100, 200, KUI_APP_HEADLESS);
    KuiNode cards[4];
    /* rotateY alone, with a hair of rotateX, again far to the right: the same card each time. The
     * second frame matters, since a lone rotateY was lost when a layout ran without a change. */
    for (int frame = 0; frame < 3; frame++) {
        KuiNode root = page(app, 1100, 200);
        for (int i = 0; i < 4; i++) {
            char key[16], name[16];
            snprintf(key, sizeof(key), "card%d", i);
            snprintf(name, sizeof(name), "sheet%d", i);
            cards[i] = card(app, root, key, places[i], turn, i % 2 ? 0.0001 : 0);
            KuiNode sheet = at(app, KUI_BOX, cards[i], name, 0, 0, 200, 160);
            kui_node_flag(app, sheet, KUI_FLAG_CLIP, true);
            for (int corner = KUI_PROP_RADIUS_TL; corner <= KUI_PROP_RADIUS_BR; corner++) kui_node_f32(app, sheet, corner, 20);
            snprintf(name, sizeof(name), "ink%d", i);
            kui_node_color(app, at(app, KUI_BOX, sheet, name, -50, -50, 300, 260), KUI_PROP_FILL, 0x000000FF);
        }
        kui_frame_end(app);
        SDL_Surface *s = seen(app);
        for (int i = 0; i < 4; i++) {
            double left, right, middle = places[i] + 100;
            edges(s, 100, (int)places[i] - 5, (int)places[i] + 205, &left, &right);
            NEAR(left, middle + lands(-100, turn), 1.01);
            NEAR(right, middle + lands(100, turn), 1.01);
            /* The clip turns with the card: its round corner stays empty. */
            CHECK(channel(s, (int)(middle + lands(-97, turn)), 100 - 88, 0) > 200);
        }
        SDL_DestroySurface(s);
    }
    for (int i = 0; i < 4; i++) {
        double middle = places[i] + 100;
        CHECK(kui_node_contains(app, cards[i], middle + lands(-100, turn) + 2, 100));
        CHECK(!kui_node_contains(app, cards[i], middle + lands(-100, turn) - 2, 100));
        CHECK(kui_node_contains(app, cards[i], middle + lands(100, turn) - 2, 100));
        CHECK(!kui_node_contains(app, cards[i], middle + lands(100, turn) + 2, 100));
    }
    kui_app_destroy(app);

    /* A child's own turn is about its own middle, inside the plane of its tilted parent. */
    app = kui_app_create("tilt", 600, 200, KUI_APP_HEADLESS);
    KuiNode root = page(app, 600, 200);
    KuiNode parent = card(app, root, "parent", 350, turn, 0);
    KuiNode child = at(app, KUI_BOX, parent, "child", 0, 0, 200, 160);
    kui_node_f32(app, child, KUI_PROP_ROTATE_Y, 60 * M_PI / 180);
    kui_node_color(app, child, KUI_PROP_FILL, 0x000000FF);
    kui_frame_end(app);
    SDL_Surface *s = seen(app);
    double left, right;
    edges(s, 100, 300, 600, &left, &right);
    /* The view's perspective reaches every box inside it, so the child is projected by its own turn
     * first and then with the plane it lies in. */
    const double own = 60 * M_PI / 180;
    NEAR(left, 450 + lands(lands(-100, own), turn), 1.01);
    NEAR(right, 450 + lands(lands(100, own), turn), 1.01);
    SDL_DestroySurface(s);
    kui_app_destroy(app);

    /* An inset shadow with a negative spread starts outside the box, so the box stays clean. */
    app = kui_app_create("tilt", 200, 200, KUI_APP_HEADLESS);
    root = page(app, 200, 200);
    KuiNode box = at(app, KUI_BOX, root, "box", 50, 50, 100, 100);
    kui_node_color(app, box, KUI_PROP_FILL, 0xFFFFFFFF);
    kui_node_color(app, box, KUI_PROP_SHADOW_COLOR, 0x000000FF);
    kui_node_i32(app, box, KUI_PROP_SHADOW_INSET, 1);
    kui_node_f32(app, box, KUI_PROP_SHADOW_SPREAD, -10);
    kui_node_f32(app, box, KUI_PROP_SHADOW_Y, 20);
    kui_frame_end(app);
    s = seen(app);
    /* Moved down 20 and out 10, the shadow covers the top 10 points and nothing else. */
    NEAR(ink(s, 0, 50, 50, 150, 150), 1000, 12);
    CHECK(channel(s, 100, 55, 0) < 10);
    CHECK(channel(s, 100, 65, 0) > 245 && channel(s, 53, 100, 0) > 245 && channel(s, 100, 146, 0) > 245);
    SDL_DestroySurface(s);
    kui_app_destroy(app);
    if (failures) fprintf(stderr, "tilt: %d failures\n", failures);
    else puts("tilt passed");
    return failures ? 1 : 0;
}
