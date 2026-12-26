/* The words that the engine shows itself, in the language that the framework hands over. */
#include "../src/internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void says(const char *english, const char *app, const char *expected) {
    char out[64];
    kui_say(out, sizeof(out), english, app);
    if (strcmp(out, expected) != 0) {
        fprintf(stderr, "FAIL: %s gave %s, not %s\n", english, out, expected);
        failures++;
    }
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("words", 100, 100, KUI_APP_HEADLESS);
    says("Cancel", NULL, "Cancel");
    says("Quit {app}", "Notes", "Quit Notes");
    kui_app_words(app, "Cancel\tAbbrechen\nQuit {app}\t{app} beenden\nOpen\t\nClose Window\tFenster zu");
    says("Cancel", NULL, "Abbrechen");
    says("Quit {app}", "Notes", "Notes beenden");
    says("Quit {app}", NULL, "{app} beenden");
    /* A longer text that starts the same is another one, and an empty line keeps the table readable. */
    says("Close", NULL, "Close");
    says("Close Window", NULL, "Fenster zu");
    says("Open", NULL, "");
    /* One event tells objects that keep their words. */
    bool told = false;
    while (kui_event_poll(app, 0.0)) told = true;
    if (!told) { fprintf(stderr, "FAIL: nothing was posted\n"); failures++; }
    /* A cut never splits a letter. */
    kui_app_words(app, "Save\tשמירה");
    char small[6];
    kui_say(small, sizeof(small), "Save", NULL);
    if (strcmp(small, "שמ") != 0) { fprintf(stderr, "FAIL: cut to %s\n", small); failures++; }
    char exact[11];
    kui_say(exact, sizeof(exact), "Save", NULL);
    if (strcmp(exact, "שמירה") != 0) { fprintf(stderr, "FAIL: exact room gave %s\n", exact); failures++; }
    kui_app_words(app, "");
    says("Save", NULL, "Save");
    kui_app_words(app, NULL);
    kui_app_words(0, "Save\tX");
    says("Save", NULL, "Save");
    kui_app_destroy(app);
    if (failures == 0) printf("words tests passed\n");
    return failures == 0 ? 0 : 1;
}
