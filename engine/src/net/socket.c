/* Live connections (WebSocket, RFC 6455) for apps.
 *
 * The app thread owns the record: it sends, takes the messages that arrived and closes. A
 * backend holds the socket: NSURLSession on Apple platforms (socket_apple.m), WinHTTP on Windows
 * (socket_win32.c) and frames of our own over a byte stream elsewhere (socket_stream.c). News
 * reaches the app as one worker event, and no second one is posted until the app has read
 * the first, so a burst of messages costs one event. */
#include "net/socket.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* An app that leaves this much unread has stopped listening. */
#define WAITING_MAX (4 * KUI_SOCKET_MESSAGE_MAX)

static SDL_Mutex *g_lock;
static KuiSocket **g_lives;
static int g_count, g_cap;
/* Far from the ids of HTTP requests, which reach an app through the same kind of event. */
static int g_next_id = 1 << 30;

/* Callers hold g_lock. */
static int find_index(KuiApp app, int id) {
    for (int i = 0; i < g_count; i++) {
        if (g_lives[i]->id == id && g_lives[i]->app == app) return i;
    }
    return -1;
}

static KuiSocket *find_live(KuiApp app, int id) {
    int index = find_index(app, id);
    return index >= 0 ? g_lives[index] : NULL;
}

static void release(KuiSocket *live) {
    if (--live->references > 0) return;
    while (live->first != NULL) {
        KuiSocketMessage *next = live->first->next;
        free(live->first);
        live->first = next;
    }
    free(live->current);
    if (live->backend != NULL) kui_socket_backend_free(live);
    free(live->url);
    free(live->headers);
    free(live);
}

static void post(KuiSocket *live) {
    if (live->abandoned || live->posted) return;
    live->posted = true;
    kui_app_post(live->app, live->msg, (void *)(intptr_t)live->id);
    kui_wake(live->app);
}

void kui_socket_opened(KuiSocket *live) {
    SDL_LockMutex(g_lock);
    live->state = 1;
    post(live);
    SDL_UnlockMutex(g_lock);
}

bool kui_socket_arrived(KuiSocket *live, const char *text, size_t length) {
    KuiSocketMessage *message = malloc(sizeof(*message) + length + 1);
    if (message == NULL) return false;
    message->next = NULL;
    message->length = length;
    if (length > 0) memcpy(message->text, text, length);
    message->text[length] = '\0';
    SDL_LockMutex(g_lock);
    bool keep = !live->abandoned && live->waiting + length <= WAITING_MAX;
    if (keep) {
        if (live->last != NULL) live->last->next = message;
        else live->first = message;
        live->last = message;
        live->waiting += length;
        post(live);
    }
    SDL_UnlockMutex(g_lock);
    if (!keep) free(message);
    return keep;
}

void kui_socket_over(KuiSocket *live, int code, const char *reason, size_t length) {
    if (length >= sizeof(live->reason)) length = sizeof(live->reason) - 1;
    /* A cut must not split a character. */
    while (length > 0 && reason[length] != '\0' && ((unsigned char)reason[length] & 0xc0) == 0x80) length--;
    SDL_LockMutex(g_lock);
    live->state = live->state == 1 ? 3 : 2;
    live->code = code;
    if (length > 0) memcpy(live->reason, reason, length);
    live->reason[length] = '\0';
    post(live);
    release(live);
    SDL_UnlockMutex(g_lock);
}

int kui_socket_open(KuiApp app, const char *url, const char *headers, const char *certificate, int msg) {
    if (app == 0 || url == NULL) return 0;
    /* ws and wss name the same connections as http and https. */
    const char *rest = strstr(url, "://");
    bool secure = SDL_strncasecmp(url, "wss://", 6) == 0 || SDL_strncasecmp(url, "https://", 8) == 0;
    if (rest == NULL || rest[3] == '\0' ||
        (!secure && SDL_strncasecmp(url, "ws://", 5) != 0 && SDL_strncasecmp(url, "http://", 7) != 0)) return 0;
    if (g_lock == NULL) g_lock = SDL_CreateMutex(); /* The first call comes before any backend thread. */
    KuiSocket *live = calloc(1, sizeof(*live));
    if (live == NULL) return 0;
    size_t length = strcspn(rest, "#");
    live->url = malloc(length + 6);
    live->headers = malloc(headers != NULL ? strlen(headers) + 1 : 1);
    if (live->url == NULL || live->headers == NULL) {
        free(live->url);
        free(live->headers);
        free(live);
        return 0;
    }
    strcpy(live->url, secure ? "https" : "http");
    strncat(live->url, rest, length);
    strcpy(live->headers, headers != NULL ? headers : "");
    live->pin = kui_pin_read(certificate, url);
    live->app = app;
    live->msg = msg;
    live->references = 2;
    SDL_LockMutex(g_lock);
    if (g_count == g_cap) {
        int cap = g_cap == 0 ? 8 : g_cap * 2;
        KuiSocket **grown = realloc(g_lives, (size_t)cap * sizeof(*grown));
        if (grown == NULL) {
            live->references = 1;
            release(live);
            SDL_UnlockMutex(g_lock);
            return 0;
        }
        g_lives = grown;
        g_cap = cap;
    }
    int id = live->id = g_next_id++;
    g_lives[g_count++] = live;
    SDL_UnlockMutex(g_lock);
    if (getenv("KUI_HEADLESS") != NULL && getenv("KUI_HTTP_LIVE") == NULL) {
        /* Headless runs are tests: they never reach the network. */
        kui_socket_over(live, 0, "", 0);
    } else if (live->pin.kind == KUI_PIN_BAD) {
        kui_socket_over(live, KUI_SOCKET_WRONG_CERTIFICATE, "", 0);
    } else {
        kui_socket_backend_start(live);
    }
    return id;
}

/* The record with a reference for the caller while its backend still runs, or NULL. */
static KuiSocket *running(KuiApp app, int id) {
    if (g_lock == NULL) return NULL;
    SDL_LockMutex(g_lock);
    KuiSocket *live = find_live(app, id);
    if (live != NULL && live->state < 2) live->references++;
    else live = NULL;
    SDL_UnlockMutex(g_lock);
    return live;
}

static void done(KuiSocket *live) {
    SDL_LockMutex(g_lock);
    release(live);
    SDL_UnlockMutex(g_lock);
}

int kui_socket_state(KuiApp app, int id) {
    if (g_lock == NULL) return 2;
    SDL_LockMutex(g_lock);
    KuiSocket *live = find_live(app, id);
    int state = live != NULL ? live->state : 2;
    if (live != NULL) live->posted = false;
    SDL_UnlockMutex(g_lock);
    return state;
}

int kui_socket_code(KuiApp app, int id) {
    if (g_lock == NULL) return 0;
    SDL_LockMutex(g_lock);
    KuiSocket *live = find_live(app, id);
    int code = live != NULL ? live->code : 0;
    SDL_UnlockMutex(g_lock);
    return code;
}

int kui_socket_failure(KuiApp app, int id) {
    if (g_lock == NULL) return KUI_FAILURE_NONE;
    SDL_LockMutex(g_lock);
    KuiSocket *live = find_live(app, id);
    int failure = KUI_FAILURE_NONE;
    if (live != NULL && live->state >= 2) {
        if (live->code == KUI_SOCKET_WRONG_CERTIFICATE) failure = KUI_FAILURE_CERTIFICATE;
        else if (live->code == 0) failure = live->failure != 0 ? live->failure : KUI_FAILURE_OTHER;
    }
    SDL_UnlockMutex(g_lock);
    return failure;
}

int kui_socket_reason_byte(KuiApp app, int id, int index) {
    if (g_lock == NULL) return -1;
    SDL_LockMutex(g_lock);
    KuiSocket *live = find_live(app, id);
    int byte = live != NULL && index >= 0 && (size_t)index < strlen(live->reason) ? (unsigned char)live->reason[index] : -1;
    SDL_UnlockMutex(g_lock);
    return byte;
}

int kui_socket_next(KuiApp app, int id) {
    if (g_lock == NULL) return -1;
    SDL_LockMutex(g_lock);
    KuiSocket *live = find_live(app, id);
    int length = -1;
    if (live != NULL) {
        free(live->current);
        live->current = live->first;
        if (live->current != NULL) {
            live->first = live->current->next;
            if (live->first == NULL) live->last = NULL;
            live->waiting -= live->current->length;
            length = (int)live->current->length;
        }
    }
    SDL_UnlockMutex(g_lock);
    return length;
}

int kui_socket_byte(KuiApp app, int id, int index) {
    if (g_lock == NULL) return -1;
    SDL_LockMutex(g_lock);
    KuiSocket *live = find_live(app, id);
    int byte = live != NULL && live->current != NULL && index >= 0 && (size_t)index < live->current->length
        ? (unsigned char)live->current->text[index] : -1;
    SDL_UnlockMutex(g_lock);
    return byte;
}

bool kui_socket_send(KuiApp app, int id, const char *text) {
    KuiSocket *live = text != NULL ? running(app, id) : NULL;
    if (live == NULL) return false;
    SDL_LockMutex(g_lock);
    bool open = live->state == 1;
    SDL_UnlockMutex(g_lock);
    if (open) kui_socket_backend_send(live, text, strlen(text));
    done(live);
    return open;
}

void kui_socket_close(KuiApp app, int id) {
    KuiSocket *live = running(app, id);
    if (live != NULL) {
        kui_socket_backend_close(live);
        done(live);
    }
    if (g_lock == NULL) return;
    SDL_LockMutex(g_lock);
    int index = find_index(app, id);
    if (index >= 0) {
        live = g_lives[index];
        g_lives[index] = g_lives[--g_count];
        live->abandoned = true;
        release(live);
    }
    SDL_UnlockMutex(g_lock);
}

void kui_socket_shutdown(KuiApp app) {
    for (;;) {
        int id = 0;
        if (g_lock == NULL) return;
        SDL_LockMutex(g_lock);
        for (int i = 0; i < g_count && id == 0; i++) {
            if (g_lives[i]->app == app) id = g_lives[i]->id;
        }
        SDL_UnlockMutex(g_lock);
        if (id == 0) return;
        kui_socket_close(app, id);
    }
}
