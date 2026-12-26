/* What a screen reader hears without asking: a node with the role `status` or `alert` when it appears and when
 * its text changes, and nothing for the page that the app opens with. */
#include "../src/internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static KuiApp app;

/* One frame with a status, an alert and a plain text. NULL leaves one out. */
static void hears(const char *status, const char *alert, const char *heard, int count) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_text(app, kui_node(app, KUI_TEXT, root, "plain"), heard);
    if (status != NULL) {
        KuiNode toast = kui_node(app, KUI_ROW, root, "toast");
        kui_node_role(app, toast, "status");
        kui_node_text(app, kui_node(app, KUI_TEXT, toast, "words"), status);
    }
    if (alert != NULL) {
        KuiNode problem = kui_node(app, KUI_TEXT, root, "problem");
        kui_node_role(app, problem, "alert");
        kui_node_text(app, problem, alert);
    }
    kui_frame_end(app);
    KuiAppRec *rec = kui_internal_app(app);
    if (rec->said_count != count || strcmp(rec->said, heard) != 0) {
        fprintf(stderr, "FAIL: heard %d \"%s\", not %d \"%s\"\n", rec->said_count, rec->said, count, heard);
        failures++;
    }
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    app = kui_app_create("spoken", 300, 200, KUI_APP_HEADLESS);
    hears("Ready", NULL, "", 0);
    hears("Ready", NULL, "", 0);
    hears("Saved", NULL, "Saved", 1);
    hears("Saved", NULL, "Saved", 1);
    hears(NULL, "Write a number", "Write a number", 2);
    hears("Saved", "Write a number", "Saved", 3);
    hears("", "Write a number", "Saved", 3);
    hears("Saved", NULL, "Saved", 4);
    kui_app_destroy(app);
    if (failures == 0) printf("spoken tests passed\n");
    return failures != 0;
}
