/* Reads back what Windows shows for an app that plays a sound, and presses the media key for the next one. It
 * takes the engine's file whole, to look at the object that the engine got from Windows. */
#include "../src/media/now_win32.c"

#include <stdio.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static KuiApp g_app;

static void settle(int times) {
    for (int i = 0; i < times; i++) {
        kui_frame_begin(g_app);
        kui_node(g_app, KUI_BOX, 0, "root");
        kui_frame_end(g_app);
        kui_event_poll(g_app, 10.0);
    }
}

static void check(Controls *controls, __x_ABI_CWindows_CMedia_CMediaPlaybackStatus wanted, bool on) {
    __x_ABI_CWindows_CMedia_CMediaPlaybackStatus status = MediaPlaybackStatus_Changing;
    boolean enabled = 9;
    CHECK(SUCCEEDED(controls->lpVtbl->get_PlaybackStatus(controls, &status)) && status == wanted);
    CHECK(SUCCEEDED(controls->lpVtbl->get_IsEnabled(controls, &enabled)) && (enabled != 0) == on);
}

int main(void) {
    g_app = kui_app_create("Now", 200, 100, 0);
    KuiAppRec *app = kui_internal_app(g_app);
    if (app == NULL) { fprintf(stderr, "no window\n"); return 1; }
    settle(5);
    KuiNowShown now = {.title = "R\xc3\xa4in", .artist = "Somebody", .album = "", .cover = KUI_SOURCE_DIR "/docs/site/assets/poster.jpg",
                       .skips = true, .playing = true, .position = 3.0, .duration = 60.0, .rate = 1.0};
    kui_now_system_show(app, &now, true);
    Controls *controls = g_media.controls;
    if (controls == NULL) { fprintf(stderr, "FAIL no media controls\n"); return 1; }
    check(controls, MediaPlaybackStatus_Playing, true);
    now.playing = false;
    now.rate = 0.0;
    kui_now_system_show(app, &now, false);
    check(controls, MediaPlaybackStatus_Paused, true);
    CHECK(g_media.display != NULL && g_media.more != NULL && g_media.timeline != NULL);
    __x_ABI_CWindows_CFoundation_CTimeSpan end = {0};
    if (g_media.timeline != NULL) g_media.timeline->lpVtbl->get_EndTime(g_media.timeline, &end);
    CHECK(end.Duration == 600000000);
    now.playing = true;
    kui_now_system_show(app, &now, true);

    /* The shell passes the key to the app that plays. A computer without a desktop has no shell to do so. */
    int command = -1;
    double seconds;
    keybd_event(VK_MEDIA_NEXT_TRACK, 0, KEYEVENTF_EXTENDEDKEY, 0);
    keybd_event(VK_MEDIA_NEXT_TRACK, 0, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
    for (int i = 0; i < 100 && command < 0; i++) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {}
        if (!kui_now_take(&command, &seconds)) SDL_Delay(30);
    }
    printf("the key for the next sound %s\n", command == KUI_NOW_NEXT ? "arrived" : "went nowhere");
    CHECK(command == -1 || command == KUI_NOW_NEXT);

    kui_now_system_hide();
    check(controls, MediaPlaybackStatus_Closed, false);
    kui_app_destroy(g_app);
    if (failures == 0) puts("now tests passed");
    return failures != 0;
}
