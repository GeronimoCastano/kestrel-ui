/* Network transport for the JavaScript host: http:// requests on a worker thread and
 * data: URLs decoded at once. Internal to the engine. The worker never touches
 * JavaScript. It wakes the event loop when a request finishes, and the host takes
 * the result on its own thread. */
#ifndef KUI_JS_NET_H
#define KUI_JS_NET_H

#include <stdbool.h>
#include <stddef.h>

#define KUI_NET_MAX_URL 2048
#define KUI_NET_MAX_BODY ((size_t)64 * 1024 * 1024)
#define KUI_NET_MAX_HEADERS ((size_t)64 * 1024)
#define KUI_NET_MAX_REDIRECTS 20

typedef struct KuiNetRequest KuiNetRequest;

typedef enum KuiNetRedirect {
    KUI_NET_REDIRECT_FOLLOW = 0,  /* follow Location headers, up to KUI_NET_MAX_REDIRECTS */
    KUI_NET_REDIRECT_ERROR = 1,   /* any redirect response is a transport error */
    KUI_NET_REDIRECT_MANUAL = 2   /* return the 3xx response as it arrived */
} KuiNetRedirect;

typedef struct KuiNetSpec {
    const char *method;          /* a token such as GET; copied by kui_net_start */
    const char *url;             /* absolute http://, https:// or data: URL; copied */
    const char *headers;         /* "Name: value\r\n" lines, or NULL; copied */
    const unsigned char *body;   /* copied by kui_net_start, or NULL */
    size_t body_length;
    KuiNetRedirect redirect;
} KuiNetSpec;

typedef struct KuiNetResult {
    bool transport_ok;           /* false: there is no response and error says why */
    int status;                  /* 0 when transport_ok is false */
    char status_text[64];
    char *headers;               /* "Name: value\r\n" lines without the status line; owned */
    size_t headers_length;
    unsigned char *body;         /* owned; NULL when there is no body */
    size_t body_length;
    char url[KUI_NET_MAX_URL];   /* the URL after redirects */
    int redirects;               /* how many Location headers were followed */
    char error[192];
} KuiNetResult;

/* Starts a request. Returns NULL only when memory runs out. Every other failure is
 * reported through the result, so the host settles every request the same way. */
KuiNetRequest *kui_net_start(const KuiNetSpec *spec);

/* True once the result can be taken. Safe to call from the host thread at any time. */
bool kui_net_finished(KuiNetRequest *request);

/* Moves the result out and frees the request. Call only after kui_net_finished
 * returned true. The caller frees the result with kui_net_result_free. */
void kui_net_take(KuiNetRequest *request, KuiNetResult *result);

/* Gives up on a request: asks the worker to stop and frees everything without
 * waiting for it. Works whether the request is running or finished. The request
 * must not be used afterwards. */
void kui_net_abandon(KuiNetRequest *request);

void kui_net_result_free(KuiNetResult *result);

#endif
