#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

/* What the macOS, iOS and Android accessibility elements call for a press (src/internal.h). */
void kui_app_post_assistive(KuiApp handle, int msg, int step, uint64_t node);

static int handled_key;
static int handled_mods;
static bool post_during_key;

static void on_key(KuiApp app, int key, int mods) {
    handled_key = key;
    handled_mods = mods;
    if (post_during_key) kui_app_post(app, 91, NULL);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("window-key", 320, 200, KUI_APP_HEADLESS);
    if (app == 0) return 1;
    kui_app_set_key_handler(app, on_key);
    if (!kui_app_key(app, 65, 0) || handled_key != 65 || handled_mods != 0) {
        fprintf(stderr, "window key handler did not receive A\n");
        return 1;
    }
    kui_app_shortcut(app, 66, 0, 77);
    handled_key = 0;
    if (!kui_app_key(app, 66, 0) || handled_key != 0) {
        fprintf(stderr, "shortcut did not take precedence over window handler\n");
        return 1;
    }
    /* Posting from inside the OS-event handler deterministically exercises
     * the same ordering as a worker posting during SDL event mapping. */
    while (kui_event_poll(app, 0.0)) {}
    post_during_key = true;
    SDL_Event event = {0};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_Z;
    event.key.scancode = SDL_SCANCODE_Y;
    event.key.repeat = true;
    if (!SDL_PushEvent(&event) || !kui_event_poll(app, 0.0) ||
        !kui_event_is(app, KUI_EVENT_KEY_DOWN) || kui_event_key(app) != SDLK_Z ||
        kui_event_scancode(app) != SDL_SCANCODE_Y || !kui_event_repeat(app) ||
        !kui_event_poll(app, 0.0) || !kui_event_is(app, KUI_EVENT_WORKER) ||
        kui_event_msg(app) != 91) {
        fprintf(stderr, "the native key must arrive before the post made during its handler\n");
        return 1;
    }
    /* An accessibility press is a completed click: apps that act on
     * kui_event_activated must receive it. 256 of them fill every queue slot. */
    for (int i = 0; i < 256; i++) {
        kui_app_post_assistive(app, 500 + i, 0, 0);
        if (!kui_event_poll(app, 0.0) || !kui_event_activated(app) || kui_event_msg(app) != 500 + i) {
            fprintf(stderr, "an accessibility press must activate its control\n");
            return 1;
        }
    }
    kui_prevent_activation(app);
    if (kui_event_activated(app)) return 1;
    /* A step reuses one of those slots and must still arrive as a step. */
    kui_app_post_step(app, 92, -1);
    if (!kui_event_poll(app, 0.0) || !kui_event_is(app, KUI_EVENT_WORKER) || kui_event_activated(app) ||
        kui_event_msg(app) != 92 || kui_event_step(app) != -1) {
        fprintf(stderr, "an accessibility step must not arrive as a press\n");
        return 1;
    }
    kui_app_post(app, 93, NULL);
    if (!kui_event_poll(app, 0.0) || kui_event_activated(app) || kui_event_msg(app) != 93) {
        fprintf(stderr, "a worker post must not count as a press\n");
        return 1;
    }
    kui_app_set_key_handler(app, NULL);
    if (kui_app_key(app, 67, 0)) {
        fprintf(stderr, "unhandled key reported as handled\n");
        return 1;
    }
    kui_app_destroy(app);
    printf("window key tests passed\n");
    return 0;
}
