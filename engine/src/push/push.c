/* The address that Apple or Google gave this device, for kui.push. A program has one. */
#include "push.h"

#include <string.h>

static struct {
    SDL_Mutex *lock;
    KuiApp app;
    int msg, state;
    bool pretends;
    char service[16], token[4097], problem[256];
} g;

void kui_push_tell(int state, const char *service, const char *token, const char *why) {
    SDL_LockMutex(g.lock);
    bool news = state != g.state || SDL_strcmp(g.token, token) != 0;
    g.state = state;
    SDL_strlcpy(g.service, service, sizeof g.service);
    SDL_strlcpy(g.token, token, sizeof g.token);
    SDL_strlcpy(g.problem, why, sizeof g.problem);
    KuiApp app = g.app;
    int msg = g.msg;
    SDL_UnlockMutex(g.lock);
    if (news) kui_app_post(app, msg, NULL);
}

/* The answer of a service that a test plays. */
static void pretend(KuiAppRec *app) {
    const char *says = app->push_says[0] != '\0' ? app->push_says : "apple-test pretend-device";
    if (strcmp(says, "refused") == 0) kui_push_tell(KUI_PUSH_REFUSED, "", "", "");
    else if (strncmp(says, "error:", 6) == 0) kui_push_tell(KUI_PUSH_FAILED, "", "", says + 6);
    else {
        char service[16];
        const char *space = strchr(says, ' ');
        size_t length = space != NULL ? (size_t)(space - says) + 1 : 1;
        SDL_strlcpy(service, says, length < sizeof service ? length : sizeof service);
        kui_push_tell(KUI_PUSH_ON, service, space != NULL ? space + 1 : says, "");
    }
}

/* A test changed the answer. A device that is on gets the new address, as a real one does now and then. */
static void pretend_again(KuiAppRec *app) {
    if (g.app == app->handle && g.state == KUI_PUSH_ON) pretend(app);
}

int kui_push_open(KuiApp handle, bool ask, int msg) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return KUI_PUSH_NONE;
    if (g.lock == NULL) g.lock = SDL_CreateMutex();
    if (g.lock == NULL) return KUI_PUSH_NONE;
    SDL_LockMutex(g.lock);
    if (g.app != handle || g.state == KUI_PUSH_NONE) {
        g.state = KUI_PUSH_OFF;
        g.token[0] = g.service[0] = g.problem[0] = '\0';
    }
    g.app = handle;
    g.msg = msg;
    g.pretends = app->headless;
    if (ask && g.state != KUI_PUSH_ON) g.state = KUI_PUSH_ASKING;
    SDL_UnlockMutex(g.lock);
    if (app->headless) {
        app->push_pretend = pretend_again;
        if (ask) pretend(app);
    } else if (!kui_push_system_open(ask)) g.state = KUI_PUSH_NONE;
    return kui_push_state();
}

void kui_push_close(void) {
    if (g.lock == NULL || g.state == KUI_PUSH_NONE) return;
    if (!g.pretends) kui_push_system_close();
    SDL_LockMutex(g.lock);
    g.state = KUI_PUSH_OFF;
    g.token[0] = g.service[0] = g.problem[0] = '\0';
    SDL_UnlockMutex(g.lock);
}

int kui_push_state(void) {
    SDL_LockMutex(g.lock);
    int state = g.state;
    SDL_UnlockMutex(g.lock);
    return state;
}

/* The words may change between two bytes, so the call for the length keeps a copy for those that follow. */
static char g_read[sizeof g.token];

int kui_push_text_length(int field) {
    SDL_LockMutex(g.lock);
    SDL_strlcpy(g_read, field == 0 ? g.service : field == 1 ? g.token : g.problem, sizeof g_read);
    SDL_UnlockMutex(g.lock);
    return (int)strlen(g_read);
}

int kui_push_text_byte(int index) {
    return index >= 0 && index < (int)strlen(g_read) ? (unsigned char)g_read[index] : 0;
}

#if !defined(__ANDROID__) && !defined(__APPLE__)
bool kui_push_system_open(bool ask) { (void)ask; return false; }
void kui_push_system_close(void) {}
#endif
