/* The store of the system for kui.store: the App Store on iOS and Google Play on Android. A program has one. */
#include "store.h"

#include <stdlib.h>
#include <string.h>

static SDL_Mutex *g_lock;
static KuiApp g_app;
static int g_msg;
static char *g_state;

void kui_store_tell(const char *json) {
    char *copy = SDL_strdup(json);
    if (copy == NULL) return;
    SDL_LockMutex(g_lock);
    SDL_free(g_state);
    g_state = copy;
    KuiApp app = g_app;
    int msg = g_msg;
    SDL_UnlockMutex(g_lock);
    kui_app_post(app, msg, NULL);
}

int kui_store_open(KuiApp handle, const char *products, int msg) {
    KuiAppRec *app = kui_internal_app(handle);
    const char *pretend = getenv("KUI_STORE_PRETEND");
    if (app == NULL || products == NULL) return KUI_STORE_NONE;
    if (app->headless || (pretend != NULL && atoi(pretend) != 0)) return KUI_STORE_PRETEND;
    if (g_lock == NULL) g_lock = SDL_CreateMutex();
    if (g_lock == NULL) return KUI_STORE_NONE;
    SDL_LockMutex(g_lock);
    g_app = handle;
    g_msg = msg;
    SDL_UnlockMutex(g_lock);
    return kui_store_system_open(products) ? KUI_STORE_OPEN : KUI_STORE_NONE;
}

void kui_store_buy(const char *product) { if (g_lock != NULL && product != NULL) kui_store_system_buy(product); }
void kui_store_finish(const char *purchase) { if (g_lock != NULL && purchase != NULL) kui_store_system_finish(purchase); }
void kui_store_restore(void) { if (g_lock != NULL) kui_store_system_restore(); }

/* The state may change between two bytes, so the first call keeps a copy for those that follow. */
static char *g_read;

int kui_store_state_length(void) {
    if (g_lock == NULL) return 0;
    SDL_LockMutex(g_lock);
    SDL_free(g_read);
    g_read = g_state != NULL ? SDL_strdup(g_state) : NULL;
    SDL_UnlockMutex(g_lock);
    return g_read != NULL ? (int)strlen(g_read) : 0;
}

int kui_store_state_byte(int index) {
    return g_read != NULL && index >= 0 && index < (int)strlen(g_read) ? (unsigned char)g_read[index] : 0;
}

#if !defined(__ANDROID__) && !defined(SDL_PLATFORM_IOS)
bool kui_store_system_open(const char *products) { (void)products; return false; }
void kui_store_system_buy(const char *product) { (void)product; }
void kui_store_system_finish(const char *purchase) { (void)purchase; }
void kui_store_system_restore(void) {}
#endif
