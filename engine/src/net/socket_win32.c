/* Live connections on Windows through WinHTTP, so the system's proxies and certificate store
 * apply. WinHTTP answers pings and sends its own.
 *
 * Its calls wait, so one thread connects and reads and another writes. */
#include "net/pin_win32.h"
#include "net/socket.h"

#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <winhttp.h>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

/* An app that queues this much for a server that does not read loses the connection. */
#define UNSENT_MAX (4 * KUI_SOCKET_MESSAGE_MAX)

typedef struct {
    KuiSocket *live;
    HINTERNET session, connection, socket;
    SDL_Mutex *lock;
    SDL_Condition *changed;
    /* Under the lock. */
    KuiSocketMessage *first, *last;
    size_t unsent;
    HINTERNET cuttable; /* what kui_socket_backend_close may cancel */
    bool closing, over, finished;
    /* The reader's. */
    int code;
    char reason[128];
} Socket;

static wchar_t *wide(const char *text) {
    int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    wchar_t *out = length > 0 ? calloc((size_t)length, sizeof(wchar_t)) : NULL;
    if (out != NULL) MultiByteToWideChar(CP_UTF8, 0, text, -1, out, length);
    return out;
}

/* Closing a handle is how WinHTTP ends a call that waits in another thread. Callers hold the lock. */
static void cut(Socket *socket) {
    HINTERNET handle = socket->cuttable;
    socket->cuttable = NULL;
    if (handle != NULL) WinHttpCloseHandle(handle);
}

/* False when the app closed the connection meanwhile. The handle is then closed already. */
static bool set_cuttable(Socket *socket, HINTERNET handle) {
    SDL_LockMutex(socket->lock);
    bool ok = !socket->closing && handle != NULL;
    if (ok) socket->cuttable = handle;
    SDL_UnlockMutex(socket->lock);
    if (!ok && handle != NULL) WinHttpCloseHandle(handle);
    return ok;
}

/* Ends the thread and the connection when the server has another certificate. See pin_win32.h. */
static void CALLBACK check_certificate(HINTERNET call, DWORD_PTR context, DWORD status, void *info, DWORD length) {
    (void)info; (void)length;
    Socket *socket = (Socket *)context;
    if (socket == NULL || status != WINHTTP_CALLBACK_STATUS_SENDING_REQUEST || pin_accepts(call, &socket->live->pin)) return;
    SDL_LockMutex(socket->lock);
    socket->over = true;
    socket->cuttable = NULL;
    SDL_UnlockMutex(socket->lock);
    kui_socket_over(socket->live, KUI_SOCKET_WRONG_CERTIFICATE, "", 0);
    ExitThread(0);
}

static bool connect_to(KuiSocket *live, Socket *socket) {
    wchar_t *url = wide(live->url), *headers = wide(live->headers), *host = NULL;
    URL_COMPONENTS parts = {.dwStructSize = sizeof(parts), .dwHostNameLength = (DWORD)-1,
                            .dwUrlPathLength = (DWORD)-1, .dwExtraInfoLength = (DWORD)-1};
    HINTERNET call = NULL;
    bool ok = url != NULL && headers != NULL && WinHttpCrackUrl(url, 0, 0, &parts) && parts.dwHostNameLength > 0;
    if (ok) host = calloc(parts.dwHostNameLength + 1, sizeof(wchar_t));
    if (host != NULL) {
        memcpy(host, parts.lpszHostName, parts.dwHostNameLength * sizeof(wchar_t));
        socket->session = WinHttpOpen(L"KestrelUI", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (socket->session != NULL) socket->connection = WinHttpConnect(socket->session, host, parts.nPort, 0);
        if (socket->connection != NULL)
            call = WinHttpOpenRequest(socket->connection, L"GET", parts.lpszUrlPath, NULL, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES,
                                      parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    }
    ok = set_cuttable(socket, call);
    if (ok) {
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER, status = 0, size = sizeof(status);
        WinHttpSetOption(call, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
        WinHttpSetTimeouts(call, 60000, 60000, 60000, 60000);
        bool pinned = live->pin.kind != KUI_PIN_NONE;
        ok = (!pinned || pin_prepare(call, check_certificate, socket)) &&
             WinHttpSetOption(call, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, NULL, 0) &&
             (headers[0] == L'\0' || WinHttpAddRequestHeaders(call, headers, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) &&
             WinHttpSendRequest(call, WINHTTP_NO_ADDITIONAL_HEADERS, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(call, NULL) &&
             WinHttpQueryHeaders(call, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                 &status, &size, WINHTTP_NO_HEADER_INDEX);
        if (ok && status != 101) {
            socket->code = (int)status;
            ok = false;
        }
        if (ok) socket->socket = WinHttpWebSocketCompleteUpgrade(call, 0);
        SDL_LockMutex(socket->lock);
        cut(socket); /* the request has done its part */
        SDL_UnlockMutex(socket->lock);
        ok = ok && set_cuttable(socket, socket->socket);
        DWORD forever = 0; /* a live connection can be silent for hours */
        if (ok) WinHttpSetOption(socket->socket, WINHTTP_OPTION_RECEIVE_TIMEOUT, &forever, sizeof(forever));
    }
    free(host);
    free(headers);
    free(url);
    return ok;
}

static void refuse(Socket *socket, int code, const char *reason) {
    socket->code = code;
    SDL_strlcpy(socket->reason, reason, sizeof(socket->reason));
    WinHttpWebSocketShutdown(socket->socket, (USHORT)code, (PVOID)reason, (DWORD)strlen(reason));
}

static void read_messages(KuiSocket *live, Socket *socket) {
    char *message = NULL;
    size_t length = 0, cap = 0;
    for (;;) {
        if (cap - length < 16384) {
            char *grown = realloc(message, cap = cap == 0 ? 32768 : cap * 2);
            if (grown == NULL) break;
            message = grown;
        }
        DWORD got = 0;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE kind;
        size_t space = cap - length < KUI_SOCKET_MESSAGE_MAX ? cap - length : KUI_SOCKET_MESSAGE_MAX;
        if (WinHttpWebSocketReceive(socket->socket, message + length, (DWORD)space, &got, &kind) != NO_ERROR) break;
        if (kind == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
            USHORT code = 0;
            DWORD said = 0;
            if (WinHttpWebSocketQueryCloseStatus(socket->socket, &code, socket->reason, sizeof(socket->reason) - 1, &said) == NO_ERROR) {
                socket->code = code;
                socket->reason[said] = '\0';
            }
            WinHttpWebSocketShutdown(socket->socket, code == 1005 ? 1000 : code, NULL, 0);
            break;
        }
        length += got;
        if (length > KUI_SOCKET_MESSAGE_MAX) { refuse(socket, 1009, "a message is larger than 16 MB"); break; }
        if (kind == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE || kind == WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE) {
            refuse(socket, 1003, "this app reads text messages only");
            break;
        }
        if (kind == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) {
            if (!kui_socket_arrived(live, message, length)) { refuse(socket, 1001, "the app does not read its messages"); break; }
            length = 0;
        }
    }
    free(message);
}

static int writer_main(void *data) {
    Socket *socket = data;
    bool ok = true;
    SDL_LockMutex(socket->lock);
    while (ok && !socket->over) {
        KuiSocketMessage *message = socket->first;
        if (message != NULL) {
            socket->first = message->next;
            if (socket->first == NULL) socket->last = NULL;
            SDL_UnlockMutex(socket->lock);
            ok = WinHttpWebSocketSend(socket->socket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                                      message->length > 0 ? message->text : NULL, (DWORD)message->length) == NO_ERROR;
            SDL_LockMutex(socket->lock);
            socket->unsent -= message->length;
            free(message);
        } else if (socket->closing) {
            SDL_UnlockMutex(socket->lock);
            WinHttpWebSocketShutdown(socket->socket, 1000, NULL, 0);
            SDL_LockMutex(socket->lock);
            /* The server answers with its own goodbye. It gets a moment for that. */
            if (!socket->over) SDL_WaitConditionTimeout(socket->changed, socket->lock, KUI_SOCKET_CLOSE_MS);
            break;
        } else {
            SDL_WaitCondition(socket->changed, socket->lock);
        }
    }
    if (!socket->over) cut(socket);
    socket->finished = true;
    SDL_BroadcastCondition(socket->changed);
    SDL_UnlockMutex(socket->lock);
    return 0;
}

static int reader_main(void *data) {
    KuiSocket *live = data;
    Socket *socket = live->backend;
    if (connect_to(live, socket)) {
        SDL_Thread *writer = SDL_CreateThread(writer_main, "kui-socket-out", socket);
        if (writer != NULL) {
            kui_socket_opened(live);
            read_messages(live, socket);
        }
        SDL_LockMutex(socket->lock);
        socket->over = true;
        SDL_BroadcastCondition(socket->changed);
        if (writer != NULL && !socket->finished) SDL_WaitConditionTimeout(socket->changed, socket->lock, KUI_SOCKET_CLOSE_MS);
        cut(socket);
        SDL_UnlockMutex(socket->lock);
        if (writer != NULL) SDL_WaitThread(writer, NULL);
    }
    SDL_LockMutex(socket->lock);
    socket->over = true;
    SDL_UnlockMutex(socket->lock);
    if (socket->connection != NULL) WinHttpCloseHandle(socket->connection);
    if (socket->session != NULL) WinHttpCloseHandle(socket->session);
    kui_socket_over(live, socket->code, socket->reason, strlen(socket->reason));
    return 0;
}

void kui_socket_backend_start(KuiSocket *live) {
    Socket *socket = calloc(1, sizeof(*socket));
    if (socket != NULL) {
        socket->live = live;
        socket->lock = SDL_CreateMutex();
        socket->changed = SDL_CreateCondition();
        live->backend = socket;
        SDL_Thread *thread = SDL_CreateThread(reader_main, "kui-socket-in", live);
        if (thread != NULL) {
            SDL_DetachThread(thread);
            return;
        }
    }
    kui_socket_over(live, 0, "", 0);
}

void kui_socket_backend_send(KuiSocket *live, const char *text, size_t length) {
    Socket *socket = live->backend;
    KuiSocketMessage *message = malloc(sizeof(*message) + length + 1);
    if (message == NULL) return;
    message->next = NULL;
    message->length = length;
    memcpy(message->text, text, length + 1);
    SDL_LockMutex(socket->lock);
    if (socket->unsent > UNSENT_MAX) cut(socket);
    if (socket->over || socket->closing || socket->cuttable == NULL) {
        free(message);
    } else {
        if (socket->last != NULL) socket->last->next = message;
        else socket->first = message;
        socket->last = message;
        socket->unsent += length;
        SDL_BroadcastCondition(socket->changed);
    }
    SDL_UnlockMutex(socket->lock);
}

void kui_socket_backend_close(KuiSocket *live) {
    Socket *socket = live->backend;
    if (socket == NULL) return;
    SDL_LockMutex(socket->lock);
    socket->closing = true;
    if (socket->socket == NULL) cut(socket); /* still connecting */
    SDL_BroadcastCondition(socket->changed);
    SDL_UnlockMutex(socket->lock);
}

void kui_socket_backend_free(KuiSocket *live) {
    Socket *socket = live->backend;
    while (socket->first != NULL) {
        KuiSocketMessage *next = socket->first->next;
        free(socket->first);
        socket->first = next;
    }
    SDL_DestroyCondition(socket->changed);
    SDL_DestroyMutex(socket->lock);
    free(socket);
}
