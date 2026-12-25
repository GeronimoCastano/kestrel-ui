/* What desktop.c asks of each desktop. */
#ifndef KUI_DESKTOP_H
#define KUI_DESKTOP_H

#include "internal.h"

#define KUI_HOTKEYS 32
/* The events of tray items count from here, and those of shortcuts from 0. */
#define KUI_TRAY_FIRST 1000

typedef struct {
    char name[128];
    int scan; /* the key's place on a US keyboard, as SDL counts them */
    char typed; /* what it types there, or 0 */
    int mods;
    bool refused;
} KuiHotkey;

/* Takes the last ones back and asks for these. Each one the desktop does not give gets `refused`. */
void kui_desktop_hotkeys(KuiAppRec *app, KuiHotkey *keys, int count);
/* Safe from any thread. */
void kui_desktop_command(KuiApp app, int index);

/* `icon` is a file or NULL, and `items` one name a line. Shows, changes or, with NULL items, removes the
 * icon. Returns false when the desktop has no place for one. */
bool kui_desktop_tray(KuiAppRec *app, const char *icon, const char *items);
/* Windows and Linux: whether icons have a place, and the app's own icon, or NULL for a plain one. */
bool kui_desktop_shows_trays(void);
SDL_Surface *kui_desktop_icon(void);
/* Called once an app may go on without a window. */
void kui_desktop_keep(KuiAppRec *app);

/* Returns why it could not, or NULL. */
const char *kui_desktop_login_set(const char *program, bool on);
bool kui_desktop_login(const char *program);
#endif
