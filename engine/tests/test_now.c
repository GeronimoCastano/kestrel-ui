/* The presses on a lock screen, a keyboard or a headset, in an app without a window: what each one does to the
 * player, and how long the system may keep showing it. */
#include "../src/media/now.h"
#include "../src/internal.h"

#include <math.h>
#include <stdio.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

enum { NEWS = 7 };
static const char FILM[] = KUI_SOURCE_DIR "/docs/site/assets/clips/ui-input-type.mp4";
static KuiApp g_app;

static void settle(void) {
    kui_frame_begin(g_app);
    kui_node(g_app, KUI_BOX, 0, "root");
    kui_frame_end(g_app);
    for (int i = 0; i < 5; i++) kui_event_poll(g_app, 10.0);
}

static void press(int command, double seconds) {
    kui_now_command(command, seconds);
    settle();
}

int main(void) {
    g_app = kui_app_create("Now", 200, 100, 0);
    if (g_app == 0) { fprintf(stderr, "no app\n"); return 1; }
    int one = kui_player_open(g_app, FILM, NEWS), two = kui_player_open(g_app, FILM, NEWS);
    settle();
    press(KUI_NOW_PLAY, 0.0);
    CHECK(kui_player_state(one) == KUI_PLAYER_PAUSED); /* nothing shows, so nobody is meant */

    kui_player_show(one, "Rain", "Somebody", "", "", false, 0.0);
    CHECK(kui_now_player() == one);
    press(KUI_NOW_PLAY, 0.0);
    CHECK(kui_player_state(one) == KUI_PLAYER_PLAYING && kui_player_state(two) == KUI_PLAYER_PAUSED);
    press(KUI_NOW_TOGGLE, 0.0);
    CHECK(kui_player_state(one) == KUI_PLAYER_PAUSED);
    press(KUI_NOW_SEEK, 20.0);
    CHECK(fabs(kui_player_position(one) - 20.0) < 0.1);
    press(KUI_NOW_MOVE, -15.0);
    CHECK(fabs(kui_player_position(one) - 5.0) < 0.1);
    press(KUI_NOW_MOVE, -15.0);
    CHECK(kui_player_position(one) == 0.0);

    /* The buttons for forward and back go as far as the app says. */
    press(KUI_NOW_SEEK, 20.0);
    press(KUI_NOW_LEAP, 1.0);
    CHECK(fabs(kui_player_position(one) - 35.0) < 0.1);
    kui_player_show(one, "Rain", "Somebody", "", "", false, 10.0);
    press(KUI_NOW_LEAP, -1.0);
    CHECK(fabs(kui_player_position(one) - 25.0) < 0.1);

    /* After a call the sound comes back when it played before the call. */
    press(KUI_NOW_BREAK, 0.0);
    press(KUI_NOW_RESUME, 0.0);
    CHECK(kui_player_state(one) == KUI_PLAYER_PAUSED);
    press(KUI_NOW_PLAY, 0.0);
    press(KUI_NOW_BREAK, 0.0);
    press(KUI_NOW_RESUME, 0.0);
    CHECK(kui_player_state(one) == KUI_PLAYER_PLAYING);
    press(KUI_NOW_BREAK, 0.0);
    press(KUI_NOW_PAUSE, 0.0);
    press(KUI_NOW_RESUME, 0.0);
    CHECK(kui_player_state(one) == KUI_PLAYER_PAUSED);

    /* The first press goes to the start of this sound, and the next one to the sound before it. */
    press(KUI_NOW_SEEK, 20.0);
    press(KUI_NOW_PREVIOUS, 0.0);
    CHECK(kui_player_position(one) == 0.0 && kui_player_skip(one) == 0);
    press(KUI_NOW_PREVIOUS, 0.0);
    CHECK(kui_player_skip(one) == -1 && kui_player_skip(one) == 0);
    press(KUI_NOW_NEXT, 0.0);
    CHECK(kui_player_skip(two) == 0 && kui_player_skip(one) == 1);

    /* The last one that asks is the one that shows. */
    kui_player_show(two, "Wind", "", "", "", true, 0.0);
    press(KUI_NOW_PLAY, 0.0);
    CHECK(kui_player_state(one) == KUI_PLAYER_PAUSED && kui_player_state(two) == KUI_PLAYER_PLAYING);
    kui_player_close(one);
    CHECK(kui_now_player() == two && kui_now_wait_ms() < 0.0);

    /* The controls outlive a player for a moment, in which the next one takes them over. */
    kui_player_close(two);
    CHECK(kui_now_wait_ms() > 2000.0);
    press(KUI_NOW_PLAY, 0.0);
    int three = kui_player_open(g_app, FILM, NEWS);
    kui_player_show(three, "Snow", "", "", "", true, 0.0);
    CHECK(kui_now_player() == three && kui_now_wait_ms() < 0.0);
    kui_player_show(three, "", "", "", "", true, 0.0);
    CHECK(kui_now_player() == 0);
    kui_player_show(three, "Snow", "", "", "", true, 0.0);
    kui_player_close(three);
    SDL_Delay(3100);
    settle();
    CHECK(kui_now_player() == 0 && kui_now_wait_ms() < 0.0);

    /* A player that failed has nothing to show. */
    int none = kui_player_open(g_app, "nothing.mp3", NEWS);
    kui_player_show(none, "Nothing", "", "", "", false, 0.0);
    CHECK(kui_now_player() == 0);
    int four = kui_player_open(g_app, FILM, NEWS);
    kui_player_show(four, "Hail", "", "", "", false, 0.0);
    /* A phone app behind another one rests until it is back. SDL sends the same two events there. */
    kui_player_watch_app();
    SDL_Event moved = {.type = SDL_EVENT_DID_ENTER_BACKGROUND};
    CHECK(!kui_app_behind());
    SDL_PushEvent(&moved);
    CHECK(kui_app_behind());
    moved.type = SDL_EVENT_WILL_ENTER_FOREGROUND;
    SDL_PushEvent(&moved);
    CHECK(kui_app_behind());
    moved.type = SDL_EVENT_DID_ENTER_FOREGROUND;
    SDL_PushEvent(&moved);
    CHECK(!kui_app_behind() && !kui_player_away());

    kui_app_destroy(g_app);
    CHECK(kui_now_player() == 0);
    if (failures == 0) puts("now tests passed");
    return failures != 0;
}
