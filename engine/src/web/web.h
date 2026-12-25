/* What each system's web view gives the shared code in web.c. All calls come from the main thread. */
#pragma once
#include "../internal.h"

typedef struct KuiWebNow {
    int state;          /* KUI_WEB_ from kui.h */
    int load;           /* counts the calls of go and show, so news of the page before is not taken for this one's */
    bool drawn;         /* the page has something to show, so the view can appear without a white flash */
    bool back, forward; /* there is a page to go to */
    char title[256];
    char address[2048];
    char problem[256];
} KuiWebNow;

typedef struct KuiWebStart {
    int id;
    const char *sites; /* the hosts that may open inside the box, one on a line */
    bool remembers;    /* cookies and storage stay after the app closes */
    bool scripts;
} KuiWebStart;

/* Logical points from the top left of the window. The view covers `box`, and shows inside `part` alone. */
typedef struct KuiWebPlace {
    float box[4], part[4];
    float radius;
    bool shown;
} KuiWebPlace;

/* NULL when the system has no web view, with the reason in `problem`. */
void *kui_web_system_open(KuiAppRec *app, const KuiWebStart *start, char *problem, size_t size);
void kui_web_system_close(void *web);
void kui_web_system_go(void *web, const char *address);
void kui_web_system_show(void *web, const char *html);
void kui_web_system_move(void *web, int step); /* -1 back, 1 forward and 0 to load again */
void kui_web_system_place(void *web, const KuiWebPlace *place);
/* Asks for a picture of the page, which arrives through kui_web_shot. */
void kui_web_system_shoot(void *web);
/* The page has the keyboard. The app then sees no keys, until a click beside the page takes it back. */
bool kui_web_system_focused(void *web);
void kui_web_system_blur(void *web);

/* Linux has no view that lies above the app. Its page draws through kui_web_shot, gets the input of the app
 * here, and takes a turn with every event. */
#if defined(__linux__) && !defined(__ANDROID__)
#define KUI_WEB_PAINTS true
void kui_web_system_step(void);
void kui_web_system_input(void *web, const SDL_Event *event, float x, float y);
int kui_web_system_cursor(void *web); /* KUI_CURSOR_ of what lies under the pointer */
#else
#define KUI_WEB_PAINTS false
static inline void kui_web_system_step(void) {}
static inline void kui_web_system_input(void *web, const SDL_Event *event, float x, float y) { (void)web; (void)event; (void)x; (void)y; }
static inline int kui_web_system_cursor(void *web) { (void)web; return 0; }
#endif

/* What go and show do first. */
static inline void kui_web_begins(KuiWebNow *now) {
    now->load++;
    now->state = KUI_WEB_LOADING;
    now->problem[0] = '\0';
}

/* These four may come from any thread. */
void kui_web_tell(int id, const KuiWebNow *now);
void kui_web_shot(int id, int width, int height, size_t stride, bool bgra, const unsigned char *pixels);
/* Whether an address may open in the box. `opens` says whether the person's browser takes it instead. */
bool kui_web_stays(const char *sites, const char *address, bool *opens);
/* Opens it in the person's browser. */
void kui_web_leave(const char *address);
