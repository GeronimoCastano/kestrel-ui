#ifndef KUI_NET_HTTP_H
#define KUI_NET_HTTP_H

#include "kui/kui.h"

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
    int status;     /* -1 while running, 0 when the network failed, else the HTTP status */
    unsigned char *data;
    size_t length;
    char *response_headers; /* "Name: value\n" lines from the last response, or NULL */
    bool abandoned; /* the app freed it or closed while it ran */
} KuiHttpRequest;

/* Sends a request on a background thread; a backend calls kui_http_finish exactly once. */
void kui_http_backend_start(KuiHttpRequest *request);
void kui_http_finish(KuiHttpRequest *request, int status, const unsigned char *data, size_t length,
                     const char *headers, size_t headers_length);

#endif
