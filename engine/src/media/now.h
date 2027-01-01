/* What the system shows as playing, between the shared code in now.c and each system. */
#pragma once
#include "../internal.h"
#include "player.h"

/* The sound that the system shows on its lock screen, in its media controls and to the keys of a keyboard or
 * a headset. now.c keeps it, and each system has a now_*.c. All of it lives on the main thread, except
 * kui_now_command. */
typedef struct KuiNowShown {
    const char *title, *artist, *album;
    const char *cover;                 /* the full path of a picture, or "" */
    bool skips;                        /* the app has a next and a previous sound */
    bool timed;                        /* the app named the seconds of a leap */
    double leap;                       /* the seconds of one press on the buttons for forward and back */
    bool playing;                      /* it plays, or waits for the network */
    double position, duration, rate;   /* the rate is 0 while it stands still */
} KuiNowShown;

enum { KUI_NOW_PLAY, KUI_NOW_PAUSE, KUI_NOW_TOGGLE, KUI_NOW_NEXT, KUI_NOW_PREVIOUS, KUI_NOW_SEEK, KUI_NOW_MOVE, KUI_NOW_LEAP, KUI_NOW_BREAK, KUI_NOW_RESUME };

/* `words` says that more than the state and the position changed. */
void kui_now_system_show(KuiAppRec *app, const KuiNowShown *now, bool words);
void kui_now_system_hide(void);
/* Whether the package of this phone app allows it to play on behind other apps. */
bool kui_now_system_stays(void);
/* The person pressed something. `seconds` is the place for KUI_NOW_SEEK, the way for KUI_NOW_MOVE, and 1 or -1 for
 * KUI_NOW_LEAP. The system says KUI_NOW_BREAK when a call or another app takes the sound, and KUI_NOW_RESUME when
 * the person expects it back. */
void kui_now_command(int command, double seconds);

/* For player.c. A step without a player only looks whether the lock screen should let go. */
void kui_now_step(KuiAppRec *app, int id, const KuiPlayerNow *now, bool wanted, double rate, double clock_ms);
void kui_now_closed(int id, bool at_once);
void kui_now_moved(int id);
double kui_now_wait_ms(void);
int kui_now_player(void);
double kui_now_leap(void);
/* Takes the next press off the list. */
bool kui_now_take(int *command, double *seconds);
