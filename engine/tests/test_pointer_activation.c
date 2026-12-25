#include "internal.h"
#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A release on a node with a message activates it through the pointer path, as a finger lift does,
 * even when the node is a container (role "group") that keyboard focus cannot reach. A release on
 * another node does not activate it. */

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

#define ROLE_BYTES 64
static const char *script_path = "pointer_activation_script.jsonl";

static void write_script(const char *release_target) {
    FILE *file = fopen(script_path, "w");
    CHECK(file != NULL);
    if (file == NULL) return;
    fprintf(file,
            "{\"type\":\"wait\",\"frames\":1}\n"
            "{\"type\":\"pointer_down\",\"target\":\"card\"}\n"
            "{\"type\":\"wait\",\"frames\":1}\n"
            "{\"type\":\"pointer_up\",\"target\":\"%s\"}\n",
            release_target);
    fclose(file);
}

static void build(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode card = kui_node(app, KUI_ROW, root, "card");
    kui_node_msg(app, card, 9);
    kui_node_f32(app, card, KUI_PROP_WIDTH, 160.0);
    kui_node_f32(app, card, KUI_PROP_HEIGHT, 48.0);
    KuiNode other = kui_node(app, KUI_BOX, root, "other");
    kui_node_f32(app, other, KUI_PROP_WIDTH, 160.0);
    kui_node_f32(app, other, KUI_PROP_HEIGHT, 48.0);
    kui_frame_end(app);
}

/* Returns the message of the pointer release (0 when it hits no message), or -1 when none arrived.
 * The card's role is copied out, because the engine record goes away with the app. */
static int release_message(const char *release_target, char role_out[ROLE_BYTES]) {
    write_script(release_target);
    setenv("KUI_SCRIPT", script_path, 1);
    KuiApp app = kui_app_create("pointer-activation", 320, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    build(app);
    KuiAppRec *record = kui_internal_app(app);
    role_out[0] = '\0';
    for (int i = 0; i < record->node_count; i++) {
        if (record->nodes[i].used && strcmp(record->nodes[i].key, "card") == 0) {
            snprintf(role_out, ROLE_BYTES, "%s", record->nodes[i].role);
        }
    }
    int message = -1;
    for (int frame = 0; frame < 12 && message < 0; frame++) {
        while (kui_event_poll(app, 0.0)) {
            if (kui_event_is(app, KUI_EVENT_POINTER_UP)) message = kui_event_msg(app);
        }
        build(app);
    }
    kui_app_destroy(app);
    return message;
}

/* A screen reader names a node. The event has the node, the middle of it, and the message that it has now
 * and not the one from when the reader read it. */
static void test_assistive_press(void) {
    unsetenv("KUI_SCRIPT");
    KuiApp app = kui_app_create("assistive-press", 320, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    build(app);
    KuiNode card = kui_node_find(app, "card");
    uint64_t identity = kui_node_identity(kui_internal_app(app), (int)(card & 0xFFFFFFFFu) - 1);
    CHECK(identity != 0);
    kui_app_post_assistive(app, 1234, 0, identity);
    bool pressed = false;
    while (kui_event_poll(app, 0.0)) {
        if (!kui_event_activated(app)) continue;
        pressed = true;
        CHECK(kui_event_msg(app) == 9);
        CHECK(kui_event_node(app) == card);
        CHECK(kui_event_x(app) > 0.0 && kui_event_y(app) > 0.0);
    }
    CHECK(pressed);
    kui_app_destroy(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    test_assistive_press();

    char role[ROLE_BYTES];
    int on_card = release_message("card", role);
    CHECK(strcmp(role, "group") == 0);
    CHECK(on_card == 9);

    int on_other = release_message("other", role);
    CHECK(on_other == 0);

    remove(script_path);
    if (failures == 0) {
        printf("pointer activation tests passed\n");
        return 0;
    }
    return 1;
}
