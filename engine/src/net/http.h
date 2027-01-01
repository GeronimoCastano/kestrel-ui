#ifndef KUI_NET_HTTP_H
#define KUI_NET_HTTP_H

#include "kui/kui.h"
#include "net/pin.h"

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct KuiHttpRequest {
    int id;
    int msg;
    KuiApp app;
    char *method;
    char *url;
    char *headers;  /* "Name: value" lines separated by \n */
    char *body;
    char *save_path;
    KuiPin pin;     /* never bad once a backend has the request */
    int failure;    /* KUI_FAILURE_*, set by a backend that knows before it calls kui_http_finish */
    int status;     /* -1 while running, 0 when the network failed, else the HTTP status */
    unsigned char *data;
    size_t length;
    double received; /* body bytes so far; guarded by the request lock */
    void *task;      /* the Apple backend's task while it runs, which counts for itself */
    char *response_headers; /* "Name: value\n" lines from the last response, or NULL */
    bool abandoned; /* the app freed it or closed while it ran */
    bool held;      /* a test answers it */
    bool picture;   /* the engine asked for it itself: no event tells the app */
    bool listed;    /* the test has seen it */
    bool stopped;   /* a picture past KUI_PICTURE_LARGEST */
} KuiHttpRequest;

/* Sends a request on a background thread; a backend calls kui_http_finish exactly once. */
void kui_http_backend_start(KuiHttpRequest *request);
#if defined(__APPLE__)
/* Both run with the request lock held and a task set. */
double kui_http_backend_received(KuiHttpRequest *request);
void kui_http_backend_done(KuiHttpRequest *request);
void kui_http_backend_stop(KuiHttpRequest *request);
#endif
/* Adds to the body bytes received so far. False when a picture is too large, which ends it. */
bool kui_http_progress(KuiHttpRequest *request, size_t bytes);
void kui_http_finish(KuiHttpRequest *request, int status, const unsigned char *data, size_t length,
                     const char *headers, size_t headers_length);

/* A download of the engine's own: it wakes the window when it is done and posts no event. One that passes
 * the limit ends with status 413. */
#define KUI_PICTURE_LARGEST (32.0 * 1024 * 1024)
int kui_http_picture(KuiApp app, const char *url, const char *headers, const char *certificate, const char *save_path);

/* iOS: Apple's sign-in sheet. The address it ends on reaches the app through kui_open_push. */
bool kui_signin_sheet(KuiApp app, const char *url, const char *scheme);

#endif
