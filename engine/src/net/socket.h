#ifndef KUI_NET_SOCKET_H
#define KUI_NET_SOCKET_H

#include "kui/kui.h"
#include "net/pin.h"

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>

/* The largest message that a server may send. */
#define KUI_SOCKET_MESSAGE_MAX ((size_t)16 << 20)
#define KUI_SOCKET_PING_MS 30000
bool kui_app_behind(void); /* player.c: another app is in front of this phone app */
/* A server that sent nothing for this long, not even the answer to a ping, is gone. */
#define KUI_SOCKET_SILENT_MS 75000
#define KUI_SOCKET_CLOSE_MS 2000
/* RFC 6455 keeps this code for a failed TLS handshake. Here the server had another certificate than the pinned one. */
#define KUI_SOCKET_WRONG_CERTIFICATE 1015

typedef struct KuiSocketMessage {
    struct KuiSocketMessage *next;
    size_t length;
    char text[];
} KuiSocketMessage;

/* One attempt to hold a connection. The app and the backend own one reference each. */
typedef struct KuiSocket {
    int id;
    int msg;
    KuiApp app;
    char *url;     /* http or https, without a fragment */
    char *headers; /* "Name: value" lines separated by \n */
    KuiPin pin;    /* never bad once a backend has the record */
    void *backend; /* set by kui_socket_backend_start and read by the two calls after it */
    /* Under the lock of socket.c. */
    int references;
    int state;     /* 0 while it connects, 1 open, 2 over, 3 over after it was open */
    int code;
    int failure;   /* KUI_FAILURE_*, set by a backend that knows before it calls kui_socket_over */
    char reason[256];
    KuiSocketMessage *first, *last, *current;
    size_t waiting;
    bool posted;    /* an event waits that the app has not read */
    bool abandoned; /* the app closed it */
} KuiSocket;

/* Connects in the background. The backend calls kui_socket_over exactly once and stops there. */
void kui_socket_backend_start(KuiSocket *live);
/* Both return at once. The app's thread calls them, perhaps just after the connection ended. */
void kui_socket_backend_send(KuiSocket *live, const char *text, size_t length);
void kui_socket_backend_close(KuiSocket *live);
/* Frees live->backend, once neither the app nor the backend uses the record. */
void kui_socket_backend_free(KuiSocket *live);

void kui_socket_opened(KuiSocket *live);
/* False when the app does not keep up, so the backend has to end the connection. */
bool kui_socket_arrived(KuiSocket *live, const char *text, size_t length);
/* code: the WebSocket close code, the HTTP status of a refusal, or 0 when the network failed. */
void kui_socket_over(KuiSocket *live, int code, const char *reason, size_t length);

#endif
