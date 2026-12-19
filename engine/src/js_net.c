#include "js_net.h"

#include <SDL3/SDL.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A request is owned by the host until it hands it to the worker. The worker
 * owns the request while it runs and writes only result, which the host reads
 * after it sees KUI_NET_FINISHED. The state word decides who frees the request
 * when the host abandons it while the worker still runs. */
enum { KUI_NET_RUNNING = 0, KUI_NET_FINISHED = 1, KUI_NET_ABANDONED = 2 };

struct KuiNetRequest {
    SDL_Thread *thread;
    SDL_AtomicInt state;
    SDL_AtomicInt cancel;
    KuiNetResult result;
    char method[32];
    char *url;
    char *headers;
    unsigned char *body;
    size_t body_length;
    KuiNetRedirect redirect;
};

static void net_perform(KuiNetRequest *r);
static void net_data_url(const char *url, KuiNetResult *result);

static char *dup_text(const char *text) {
    size_t n = strlen(text);
    char *copy = malloc(n + 1);
    if (copy != NULL) memcpy(copy, text, n + 1);
    return copy;
}

static void set_error(KuiNetResult *result, const char *message) {
    result->transport_ok = false;
    result->status = 0;
    snprintf(result->error, sizeof(result->error), "%s", message);
}

/* Wakes the event loop, which may be waiting with no deadline. SDL_EVENT_USER is
 * mapped to a worker event, so the wait ends and the host gets a tick. */
static void net_wake(void) {
    SDL_Event event;
    memset(&event, 0, sizeof(event));
    event.type = SDL_EVENT_USER;
    SDL_PushEvent(&event);
}

static void request_destroy(KuiNetRequest *r) {
    free(r->url);
    free(r->headers);
    free(r->body);
    free(r);
}

static int net_worker(void *data) {
    KuiNetRequest *r = data;
    net_perform(r);
    if (SDL_CompareAndSwapAtomicInt(&r->state, KUI_NET_RUNNING, KUI_NET_FINISHED)) {
        net_wake();
        return 0;
    }
    /* The host abandoned the request while it ran, so nobody will take the result. */
    kui_net_result_free(&r->result);
    request_destroy(r);
    return 0;
}

static bool ci_prefix(const char *text, const char *lower_prefix) {
    for (; *lower_prefix != '\0'; lower_prefix++, text++) {
        if (*text == '\0' || tolower((unsigned char)*text) != (unsigned char)*lower_prefix) return false;
    }
    return true;
}

static bool ci_equal_n(const char *text, const char *lower, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (tolower((unsigned char)text[i]) != (unsigned char)lower[i]) return false;
    }
    return true;
}

KuiNetRequest *kui_net_start(const KuiNetSpec *spec) {
    KuiNetRequest *r = calloc(1, sizeof(*r));
    if (r == NULL) return NULL;
    SDL_SetAtomicInt(&r->state, KUI_NET_RUNNING);
    SDL_SetAtomicInt(&r->cancel, 0);
    r->redirect = spec->redirect;
    snprintf(r->method, sizeof(r->method), "%s", spec->method != NULL ? spec->method : "GET");
    r->url = dup_text(spec->url != NULL ? spec->url : "");
    r->headers = dup_text(spec->headers != NULL ? spec->headers : "");
    if (r->url == NULL || r->headers == NULL) {
        request_destroy(r);
        return NULL;
    }
    if (strlen(r->url) >= KUI_NET_MAX_URL) {
        set_error(&r->result, "URL is longer than 2048 bytes");
        SDL_SetAtomicInt(&r->state, KUI_NET_FINISHED);
        net_wake();
        return r;
    }
    if (spec->body_length > KUI_NET_MAX_BODY) {
        set_error(&r->result, "request body is too large");
        SDL_SetAtomicInt(&r->state, KUI_NET_FINISHED);
        net_wake();
        return r;
    }
    if (spec->body != NULL && spec->body_length > 0) {
        r->body = malloc(spec->body_length);
        if (r->body == NULL) {
            request_destroy(r);
            return NULL;
        }
        memcpy(r->body, spec->body, spec->body_length);
        r->body_length = spec->body_length;
    }
    if (ci_prefix(r->url, "data:")) {
        /* Data URLs need no socket, so they settle here and do not start a thread. */
        net_data_url(r->url, &r->result);
        SDL_SetAtomicInt(&r->state, KUI_NET_FINISHED);
        net_wake();
        return r;
    }
    r->thread = SDL_CreateThread(net_worker, "kui-net", r);
    if (r->thread == NULL) {
        set_error(&r->result, "could not start a network thread");
        SDL_SetAtomicInt(&r->state, KUI_NET_FINISHED);
        net_wake();
    }
    return r;
}

bool kui_net_finished(KuiNetRequest *request) {
    return request != NULL && SDL_GetAtomicInt(&request->state) == KUI_NET_FINISHED;
}

void kui_net_take(KuiNetRequest *request, KuiNetResult *result) {
    if (request->thread != NULL) {
        SDL_WaitThread(request->thread, NULL);
        request->thread = NULL;
    }
    *result = request->result;
    memset(&request->result, 0, sizeof(request->result));
    request_destroy(request);
}

void kui_net_abandon(KuiNetRequest *request) {
    if (request == NULL) return;
    /* The worker may free the request as soon as the state changes, so read the
     * thread handle and raise the cancel flag before the compare-and-swap. */
    SDL_SetAtomicInt(&request->cancel, 1);
    SDL_Thread *thread = request->thread;
    if (SDL_CompareAndSwapAtomicInt(&request->state, KUI_NET_RUNNING, KUI_NET_ABANDONED)) {
        if (thread != NULL) SDL_DetachThread(thread);
        return;
    }
    if (thread != NULL) SDL_WaitThread(thread, NULL);
    kui_net_result_free(&request->result);
    request_destroy(request);
}

void kui_net_result_free(KuiNetResult *result) {
    if (result == NULL) return;
    free(result->headers);
    free(result->body);
    result->headers = NULL;
    result->body = NULL;
    result->headers_length = 0;
    result->body_length = 0;
}

/* ---- data: URLs -------------------------------------------------------- */

static int hex_value(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

#include "base64.h"

/* Percent-decoding as in the WHATWG data: URL processor. Invalid escapes stay as typed. */
static unsigned char *percent_decode(const unsigned char *in, size_t n, size_t *out_len) {
    unsigned char *buf = malloc(n > 0 ? n : 1);
    if (buf == NULL) return NULL;
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        if (in[i] == '%' && i + 2 < n && hex_value(in[i + 1]) >= 0 && hex_value(in[i + 2]) >= 0) {
            buf[o++] = (unsigned char)(hex_value(in[i + 1]) * 16 + hex_value(in[i + 2]));
            i += 2;
        } else {
            buf[o++] = in[i];
        }
    }
    *out_len = o;
    return buf;
}

static size_t url_without_fragment(const char *url) {
    const char *hash = strchr(url, '#');
    return hash != NULL ? (size_t)(hash - url) : strlen(url);
}

static void net_data_url(const char *url, KuiNetResult *result) {
    size_t total = url_without_fragment(url);
    char *text = malloc(total + 1);
    if (text == NULL) {
        set_error(result, "out of memory");
        return;
    }
    memcpy(text, url, total);
    text[total] = '\0';
    const char *comma = memchr(text + 5, ',', total - 5);
    if (comma == NULL) {
        set_error(result, "invalid data URL");
        free(text);
        return;
    }
    size_t meta_start = 5;
    size_t meta_end = (size_t)(comma - text);
    while (meta_start < meta_end && text[meta_start] == ' ') meta_start++;
    while (meta_end > meta_start && text[meta_end - 1] == ' ') meta_end--;
    bool base64 = false;
    if (meta_end - meta_start >= 7 && ci_equal_n(text + meta_end - 7, ";base64", 7)) {
        base64 = true;
        meta_end -= 7;
        while (meta_end > meta_start && text[meta_end - 1] == ' ') meta_end--;
    }
    const char *mime = text + meta_start;
    size_t mime_len = meta_end - meta_start;
    const char *default_mime = "text/plain;charset=US-ASCII";
    if (mime_len == 0) {
        mime = default_mime;
        mime_len = strlen(default_mime);
    }

    const unsigned char *data = (const unsigned char *)comma + 1;
    size_t data_len = total - (size_t)(comma + 1 - text);

    /* `mime` points into `text`, so the header block is built before `text` is freed. */
    const char *prefix = "Content-Type: ";
    size_t prefix_len = strlen(prefix);
    char *headers = malloc(prefix_len + mime_len + 3);
    if (headers == NULL) {
        free(text);
        set_error(result, "out of memory");
        return;
    }
    memcpy(headers, prefix, prefix_len);
    for (size_t i = 0; i < mime_len; i++) {
        unsigned char c = (unsigned char)mime[i];
        headers[prefix_len + i] = (c >= 0x20 && c < 0x7f) ? (char)c : '?';
    }
    headers[prefix_len + mime_len] = '\r';
    headers[prefix_len + mime_len + 1] = '\n';
    headers[prefix_len + mime_len + 2] = '\0';

    unsigned char *body = NULL;
    size_t body_len = 0;
    if (base64) {
        if (!base64_decode(data, data_len, &body, &body_len)) {
            free(headers);
            free(text);
            set_error(result, "invalid base64 in data URL");
            return;
        }
    } else {
        body = percent_decode(data, data_len, &body_len);
        if (body == NULL) {
            free(headers);
            free(text);
            set_error(result, "out of memory");
            return;
        }
    }
    free(text);
    if (body_len > KUI_NET_MAX_BODY) {
        free(headers);
        free(body);
        set_error(result, "data URL is too large");
        return;
    }
    if (body_len == 0) {
        free(body);
        body = NULL;
    }

    result->transport_ok = true;
    result->status = 200;
    snprintf(result->status_text, sizeof(result->status_text), "OK");
    result->headers = headers;
    result->headers_length = prefix_len + mime_len + 2;
    result->body = body;
    result->body_length = body_len;
    snprintf(result->url, sizeof(result->url), "%s", url);
    result->redirects = 0;
}

/* ---- URLs -------------------------------------------------------------- */

#define KUI_NET_CONNECT_TIMEOUT_MS 15000u
#define KUI_NET_IDLE_TIMEOUT_MS 30000u

typedef struct NetUrl {
    char host[256];                /* lowercase, without brackets */
    bool ipv6;
    int port;
    char authority[300];           /* Host header value: brackets for IPv6, port unless 80 */
    char target[KUI_NET_MAX_URL];  /* request-target: encoded path and query */
    char text[KUI_NET_MAX_URL];    /* normalized absolute URL, fragment removed */
} NetUrl;

static bool url_fail(char *err, size_t err_len, const char *message) {
    snprintf(err, err_len, "%s", message);
    return false;
}

static bool append_text(char *out, size_t *len, size_t cap, const char *text, size_t n) {
    if (*len + n + 1 > cap) return false;
    memcpy(out + *len, text, n);
    *len += n;
    out[*len] = '\0';
    return true;
}

/* Percent-encodes bytes outside printable ASCII, and the few ASCII characters
 * that WHATWG's path and query sets encode. '%' itself is kept as typed. */
static bool append_encoded(char *out, size_t *len, size_t cap, const char *text, size_t n) {
    static const char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)text[i];
        bool plain = c > 0x20 && c < 0x7f && c != '"' && c != '<' && c != '>' &&
                     c != '`' && c != '{' && c != '}' && c != '\\';
        if (plain) {
            if (!append_text(out, len, cap, text + i, 1)) return false;
        } else {
            char esc[3] = {'%', hex[c >> 4], hex[c & 15]};
            if (!append_text(out, len, cap, esc, 3)) return false;
        }
    }
    return true;
}

/* Removes "." and ".." segments the way WHATWG URL parsing does. The path must
 * start with '/'. Returns the normalized length, or 0 when out is too small. */
static size_t normalize_path(const char *path, char *out, size_t cap) {
    const char *starts[KUI_NET_MAX_URL + 2];
    size_t lens[KUI_NET_MAX_URL + 2];
    size_t count = 0;
    const char *p = path + 1;
    for (;;) {
        const char *end = strchr(p, '/');
        bool last = end == NULL;
        size_t n = last ? strlen(p) : (size_t)(end - p);
        if (n == 1 && p[0] == '.') {
            if (last) { starts[count] = p; lens[count] = 0; count++; }
        } else if (n == 2 && p[0] == '.' && p[1] == '.') {
            if (count > 0) count--;
            if (last) { starts[count] = p; lens[count] = 0; count++; }
        } else {
            starts[count] = p;
            lens[count] = n;
            count++;
        }
        if (last) break;
        p = end + 1;
    }
    size_t o = 0;
    for (size_t i = 0; i < count; i++) {
        if (o + 1 + lens[i] >= cap) return 0;
        out[o++] = '/';
        memcpy(out + o, starts[i], lens[i]);
        o += lens[i];
    }
    if (o == 0) {
        if (cap < 2) return 0;
        out[o++] = '/';
    }
    out[o] = '\0';
    return o;
}

static bool parse_url(const char *input, NetUrl *u, char *err, size_t err_len) {
    memset(u, 0, sizeof(*u));
    size_t n = url_without_fragment(input);
    if (n >= KUI_NET_MAX_URL) return url_fail(err, err_len, "URL is longer than 2048 bytes");
    char text[KUI_NET_MAX_URL];
    memcpy(text, input, n);
    text[n] = '\0';
    if (ci_prefix(text, "https://")) return url_fail(err, err_len, "https is not supported yet");
    if (ci_prefix(text, "file:")) return url_fail(err, err_len, "file: URLs are not supported");
    if (!ci_prefix(text, "http://")) return url_fail(err, err_len, "unsupported URL scheme");

    const char *auth = text + 7;
    size_t auth_len = strcspn(auth, "/?");
    const char *rest = auth + auth_len;
    if (memchr(auth, '@', auth_len) != NULL) {
        return url_fail(err, err_len, "URLs with credentials are not supported");
    }

    const char *host = auth;
    size_t host_len = auth_len;
    const char *port_text = NULL;
    size_t port_len = 0;
    if (auth_len > 0 && auth[0] == '[') {
        const char *bracket = memchr(auth, ']', auth_len);
        if (bracket == NULL) return url_fail(err, err_len, "invalid IPv6 address");
        host = auth + 1;
        host_len = (size_t)(bracket - host);
        u->ipv6 = true;
        size_t after = (size_t)(bracket - auth) + 1;
        if (after < auth_len) {
            if (auth[after] != ':') return url_fail(err, err_len, "invalid URL authority");
            port_text = auth + after + 1;
            port_len = auth_len - after - 1;
        }
    } else {
        const char *colon = memchr(auth, ':', auth_len);
        if (colon != NULL) {
            host_len = (size_t)(colon - auth);
            port_text = colon + 1;
            port_len = auth_len - host_len - 1;
        }
    }
    if (host_len == 0 || host_len >= sizeof(u->host)) return url_fail(err, err_len, "invalid host");
    for (size_t i = 0; i < host_len; i++) {
        unsigned char c = (unsigned char)host[i];
        bool ok = u->ipv6 ? (isxdigit(c) || c == ':' || c == '.')
                          : (isalnum(c) || c == '-' || c == '.' || c == '_');
        if (!ok) return url_fail(err, err_len, "invalid host");
        u->host[i] = (char)tolower(c);
    }
    u->host[host_len] = '\0';

    u->port = 80;
    if (port_len > 0) {
        if (port_len > 5) return url_fail(err, err_len, "invalid port");
        int value = 0;
        for (size_t i = 0; i < port_len; i++) {
            if (!isdigit((unsigned char)port_text[i])) return url_fail(err, err_len, "invalid port");
            value = value * 10 + (port_text[i] - '0');
        }
        if (value < 1 || value > 65535) return url_fail(err, err_len, "invalid port");
        u->port = value;
    }
    size_t alen = (size_t)snprintf(u->authority, sizeof(u->authority), u->ipv6 ? "[%s]" : "%s", u->host);
    if (u->port != 80) snprintf(u->authority + alen, sizeof(u->authority) - alen, ":%d", u->port);

    size_t path_len = strcspn(rest, "?");
    char path[KUI_NET_MAX_URL];
    char normal[KUI_NET_MAX_URL];
    if (path_len == 0) {
        path[0] = '/';
        path[1] = '\0';
    } else {
        memcpy(path, rest, path_len);
        path[path_len] = '\0';
    }
    if (normalize_path(path, normal, sizeof(normal)) == 0) {
        return url_fail(err, err_len, "URL is longer than 2048 bytes");
    }
    size_t tlen = 0;
    if (!append_encoded(u->target, &tlen, sizeof(u->target), normal, strlen(normal))) {
        return url_fail(err, err_len, "URL is longer than 2048 bytes");
    }
    if (rest[path_len] == '?') {
        const char *query = rest + path_len + 1;
        if (!append_text(u->target, &tlen, sizeof(u->target), "?", 1) ||
            !append_encoded(u->target, &tlen, sizeof(u->target), query, strlen(query))) {
            return url_fail(err, err_len, "URL is longer than 2048 bytes");
        }
    }

    size_t xlen = 0;
    if (!append_text(u->text, &xlen, sizeof(u->text), "http://", 7) ||
        !append_text(u->text, &xlen, sizeof(u->text), u->authority, strlen(u->authority)) ||
        !append_text(u->text, &xlen, sizeof(u->text), u->target, strlen(u->target))) {
        return url_fail(err, err_len, "URL is longer than 2048 bytes");
    }
    return true;
}

#ifndef _WIN32

/* Resolves a Location value against the URL that produced it. Only http and
 * https targets are resolved; the caller re-parses the result. */
static bool resolve_location(const NetUrl *base, const char *location, char *out, size_t cap,
                             char *err, size_t err_len) {
    size_t n = strcspn(location, "#");
    if (n >= KUI_NET_MAX_URL) return url_fail(err, err_len, "Location is too long");
    char loc[KUI_NET_MAX_URL];
    memcpy(loc, location, n);
    loc[n] = '\0';

    size_t scheme_len = strspn(loc, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+-.");
    int written;
    if (scheme_len > 0 && loc[scheme_len] == ':') {
        written = snprintf(out, cap, "%s", loc);
    } else if (loc[0] == '/' && loc[1] == '/') {
        written = snprintf(out, cap, "http:%s", loc);
    } else if (loc[0] == '/') {
        written = snprintf(out, cap, "http://%s%s", base->authority, loc);
    } else if (loc[0] == '?' || loc[0] == '\0') {
        size_t path_len = strcspn(base->target, "?");
        if (loc[0] == '\0') path_len = strlen(base->target);
        written = snprintf(out, cap, "http://%s%.*s%s", base->authority, (int)path_len, base->target,
                           loc[0] == '?' ? loc : "");
    } else {
        size_t path_len = strcspn(base->target, "?");
        size_t dir_len = 0;
        for (size_t i = 0; i < path_len; i++) {
            if (base->target[i] == '/') dir_len = i + 1;
        }
        written = snprintf(out, cap, "http://%s%.*s%s", base->authority, (int)dir_len, base->target, loc);
    }
    if (written < 0 || (size_t)written >= cap) return url_fail(err, err_len, "Location is too long");
    return true;
}

#endif /* !_WIN32 */

/* ---- sockets ----------------------------------------------------------- */

#ifndef _WIN32

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

enum { NET_READY = 1, NET_TIMEOUT = 0, NET_CANCELLED = -1, NET_FAILED = -2 };

static uint64_t mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* Waits until fd is ready, checking the cancel flag every 50 milliseconds. */
static int net_wait_fd(KuiNetRequest *r, int fd, short events, uint64_t timeout_ms) {
    uint64_t deadline = mono_ms() + timeout_ms;
    for (;;) {
        if (SDL_GetAtomicInt(&r->cancel)) return NET_CANCELLED;
        uint64_t now = mono_ms();
        if (now >= deadline) return NET_TIMEOUT;
        uint64_t slice = deadline - now;
        if (slice > 50) slice = 50;
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = events;
        pfd.revents = 0;
        int rc = poll(&pfd, 1, (int)slice);
        if (rc > 0) return NET_READY;
        if (rc < 0 && errno != EINTR) return NET_FAILED;
    }
}

static int open_connection(KuiNetRequest *r, const NetUrl *u, char *err, size_t err_len) {
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    char port[8];
    snprintf(port, sizeof(port), "%d", u->port);
    struct addrinfo *list = NULL;
    if (getaddrinfo(u->host, port, &hints, &list) != 0 || list == NULL) {
        snprintf(err, err_len, "could not resolve host %s", u->host);
        return -1;
    }
    for (struct addrinfo *ai = list; ai != NULL; ai = ai->ai_next) {
        int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) continue;
        int flags = fcntl(fd, F_GETFL, 0);
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
        int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) {
            freeaddrinfo(list);
            return fd;
        }
        if (errno != EINPROGRESS) {
            close(fd);
            continue;
        }
        int rc = net_wait_fd(r, fd, POLLOUT, KUI_NET_CONNECT_TIMEOUT_MS);
        if (rc == NET_CANCELLED) {
            close(fd);
            freeaddrinfo(list);
            snprintf(err, err_len, "request was cancelled");
            return -1;
        }
        int so_error = 0;
        socklen_t size = sizeof(so_error);
        if (rc == NET_READY && getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &size) == 0 && so_error == 0) {
            freeaddrinfo(list);
            return fd;
        }
        close(fd);
    }
    freeaddrinfo(list);
    snprintf(err, err_len, "could not connect to %s", u->authority);
    return -1;
}

static bool send_all(KuiNetRequest *r, int fd, const unsigned char *data, size_t n, char *err, size_t err_len) {
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags = MSG_NOSIGNAL;
#endif
    size_t sent = 0;
    while (sent < n) {
        ssize_t w = send(fd, data + sent, n - sent, flags);
        if (w > 0) {
            sent += (size_t)w;
            continue;
        }
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            int rc = net_wait_fd(r, fd, POLLOUT, KUI_NET_IDLE_TIMEOUT_MS);
            if (rc == NET_READY) continue;
            snprintf(err, err_len, rc == NET_CANCELLED ? "request was cancelled" : "request timed out");
            return false;
        }
        snprintf(err, err_len, "connection was lost while sending");
        return false;
    }
    return true;
}

typedef struct NetConn {
    KuiNetRequest *req;
    int fd;
    unsigned char buf[16384];
    size_t pos;
    size_t len;
} NetConn;

/* Makes sure at least one byte is buffered. Returns 1 when data is buffered, 0 at
 * end of stream, or -2 with err set. */
static int conn_fill(NetConn *c, char *err, size_t err_len) {
    while (c->pos >= c->len) {
        ssize_t n = recv(c->fd, c->buf, sizeof(c->buf), 0);
        if (n > 0) {
            c->pos = 0;
            c->len = (size_t)n;
            return 1;
        }
        if (n == 0) return 0;
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            int rc = net_wait_fd(c->req, c->fd, POLLIN, KUI_NET_IDLE_TIMEOUT_MS);
            if (rc == NET_READY) continue;
            snprintf(err, err_len, rc == NET_CANCELLED ? "request was cancelled" : "response timed out");
            return -2;
        }
        snprintf(err, err_len, "connection was lost while reading");
        return -2;
    }
    return 1;
}

/* Returns the next byte, -1 at end of stream, or -2 with err set. */
static int conn_next(NetConn *c, char *err, size_t err_len) {
    int f = conn_fill(c, err, err_len);
    if (f == 0) return -1;
    if (f < 0) return -2;
    return c->buf[c->pos++];
}

typedef struct NetBuf {
    unsigned char *data;
    size_t len;
    size_t cap;
} NetBuf;

static void buf_free(NetBuf *b) {
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

static bool buf_append(NetBuf *b, const void *src, size_t n, size_t limit, const char *too_big,
                       char *err, size_t err_len) {
    if (n > limit - b->len) {
        snprintf(err, err_len, "%s", too_big);
        return false;
    }
    if (b->len + n > b->cap) {
        size_t cap = b->cap > 0 ? b->cap : 256;
        while (cap < b->len + n) cap *= 2;
        if (cap > limit) cap = limit;
        unsigned char *grown = realloc(b->data, cap);
        if (grown == NULL) {
            snprintf(err, err_len, "out of memory");
            return false;
        }
        b->data = grown;
        b->cap = cap;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
    return true;
}

/* Reads one line ended by LF, dropping a CR before the LF. */
static bool read_line(NetConn *c, NetBuf *line, size_t limit, char *err, size_t err_len) {
    line->len = 0;
    for (;;) {
        int ch = conn_next(c, err, err_len);
        if (ch == -2) return false;
        if (ch == -1) {
            snprintf(err, err_len, "the response ended early");
            return false;
        }
        if (ch == '\n') break;
        unsigned char byte = (unsigned char)ch;
        if (!buf_append(line, &byte, 1, limit, "response headers are too large", err, err_len)) return false;
    }
    if (line->len > 0 && line->data[line->len - 1] == '\r') line->len--;
    return true;
}

static bool read_exact(NetConn *c, NetBuf *out, size_t n, char *err, size_t err_len) {
    while (n > 0) {
        int f = conn_fill(c, err, err_len);
        if (f == -2) return false;
        if (f == 0) {
            snprintf(err, err_len, "the response ended early");
            return false;
        }
        size_t take = c->len - c->pos;
        if (take > n) take = n;
        if (!buf_append(out, c->buf + c->pos, take, KUI_NET_MAX_BODY, "response body is too large",
                        err, err_len)) {
            return false;
        }
        c->pos += take;
        n -= take;
    }
    return true;
}

static bool read_until_eof(NetConn *c, NetBuf *out, char *err, size_t err_len) {
    for (;;) {
        int f = conn_fill(c, err, err_len);
        if (f == -2) return false;
        if (f == 0) return true;
        size_t take = c->len - c->pos;
        if (!buf_append(out, c->buf + c->pos, take, KUI_NET_MAX_BODY, "response body is too large",
                        err, err_len)) {
            return false;
        }
        c->pos += take;
    }
}

static bool read_chunked(NetConn *c, NetBuf *body, char *err, size_t err_len) {
    NetBuf line = {NULL, 0, 0};
    bool ok = false;
    for (;;) {
        if (!read_line(c, &line, KUI_NET_MAX_HEADERS, err, err_len)) break;
        size_t size = 0;
        size_t digits = 0;
        bool malformed = false;
        for (size_t i = 0; i < line.len; i++) {
            unsigned char ch = line.data[i];
            if (ch == ';' || ch == ' ' || ch == '\t') break;
            int v = hex_value(ch);
            if (v < 0 || size > (KUI_NET_MAX_BODY >> 4)) {
                malformed = true;
                break;
            }
            size = size * 16 + (size_t)v;
            digits++;
        }
        if (malformed || digits == 0) {
            snprintf(err, err_len, "malformed chunk in the response");
            break;
        }
        if (size == 0) {
            bool trailers_ok = true;
            for (;;) {
                if (!read_line(c, &line, KUI_NET_MAX_HEADERS, err, err_len)) {
                    trailers_ok = false;
                    break;
                }
                if (line.len == 0) break;
            }
            ok = trailers_ok;
            break;
        }
        if (size > KUI_NET_MAX_BODY - body->len) {
            snprintf(err, err_len, "response body is too large");
            break;
        }
        if (!read_exact(c, body, size, err, err_len)) break;
        if (!read_line(c, &line, KUI_NET_MAX_HEADERS, err, err_len)) break;
        if (line.len != 0) {
            snprintf(err, err_len, "malformed chunk in the response");
            break;
        }
    }
    buf_free(&line);
    return ok;
}

static bool token_char(unsigned char c) {
    if (isalnum(c)) return true;
    return c != '\0' && strchr("!#$%&'*+-.^_`|~", c) != NULL;
}

static bool ci_equals(const char *text, const char *lower) {
    size_t n = strlen(lower);
    return strlen(text) == n && ci_equal_n(text, lower, n);
}

/* Methods that WHATWG forbids in fetch, checked case-insensitively. */
static bool valid_method(const char *method) {
    size_t n = strlen(method);
    if (n == 0) return false;
    for (size_t i = 0; i < n; i++) {
        if (!token_char((unsigned char)method[i])) return false;
    }
    return !ci_equals(method, "connect") && !ci_equals(method, "trace") && !ci_equals(method, "track");
}

/* Headers the transport sets itself. The page's Headers object drops these before
 * the host gets them; this check catches anything that slips through. */
static bool forbidden_request_header(const char *name, size_t n) {
    static const char *const names[] = {"host", "connection", "content-length", "transfer-encoding",
                                        "keep-alive", "upgrade", "proxy-connection"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (strlen(names[i]) == n && ci_equal_n(name, names[i], n)) return true;
    }
    return false;
}

static bool valid_request_headers(const char *headers, char *err, size_t err_len) {
    const char *p = headers;
    while (*p != '\0') {
        const char *eol = strchr(p, '\n');
        size_t line_len = eol != NULL ? (size_t)(eol - p) : strlen(p);
        size_t content = line_len;
        if (content > 0 && p[content - 1] == '\r') content--;
        if (content > 0) {
            const char *colon = memchr(p, ':', content);
            if (colon == NULL || colon == p) {
                snprintf(err, err_len, "malformed request header");
                return false;
            }
            for (const char *q = p; q < colon; q++) {
                if (!token_char((unsigned char)*q)) {
                    snprintf(err, err_len, "invalid request header name");
                    return false;
                }
            }
            if (forbidden_request_header(p, (size_t)(colon - p))) {
                snprintf(err, err_len, "forbidden request header");
                return false;
            }
        }
        if (eol == NULL) break;
        p = eol + 1;
    }
    return true;
}

/* True when the header block has a line whose name equals lower_name. */
static bool header_named(const char *headers, const char *lower_name) {
    size_t n = strlen(lower_name);
    const char *p = headers;
    while (*p != '\0') {
        const char *eol = strchr(p, '\n');
        size_t line_len = eol != NULL ? (size_t)(eol - p) : strlen(p);
        const char *colon = memchr(p, ':', line_len);
        if (colon != NULL && (size_t)(colon - p) == n && ci_equal_n(p, lower_name, n)) return true;
        if (eol == NULL) break;
        p = eol + 1;
    }
    return false;
}

/* Copies the trimmed value of the first header named lower_name. */
static bool header_value(const char *headers, const char *lower_name, char *out, size_t cap) {
    size_t n = strlen(lower_name);
    const char *p = headers;
    while (*p != '\0') {
        const char *eol = strchr(p, '\n');
        size_t line_len = eol != NULL ? (size_t)(eol - p) : strlen(p);
        const char *colon = memchr(p, ':', line_len);
        if (colon != NULL && (size_t)(colon - p) == n && ci_equal_n(p, lower_name, n)) {
            const char *v = colon + 1;
            const char *end = p + line_len;
            if (end > p && end[-1] == '\r') end--;
            while (v < end && (*v == ' ' || *v == '\t')) v++;
            while (end > v && (end[-1] == ' ' || end[-1] == '\t')) end--;
            size_t vn = (size_t)(end - v);
            if (vn >= cap) vn = cap - 1;
            memcpy(out, v, vn);
            out[vn] = '\0';
            return true;
        }
        if (eol == NULL) break;
        p = eol + 1;
    }
    return false;
}

static bool build_head(const KuiNetRequest *r, const NetUrl *u, const char *method, size_t body_len,
                       NetBuf *head, char *err, size_t err_len) {
    char line[KUI_NET_MAX_URL + 128];
    int n = snprintf(line, sizeof(line), "%s %s HTTP/1.1\r\nHost: %s\r\n", method, u->target, u->authority);
    if (n < 0 || (size_t)n >= sizeof(line)) {
        snprintf(err, err_len, "URL is longer than 2048 bytes");
        return false;
    }
    if (!buf_append(head, line, (size_t)n, KUI_NET_MAX_HEADERS + KUI_NET_MAX_URL, "request is too large", err, err_len)) {
        return false;
    }
    size_t user_len = strlen(r->headers);
    if (!buf_append(head, r->headers, user_len, KUI_NET_MAX_HEADERS + KUI_NET_MAX_URL, "request is too large", err, err_len)) {
        return false;
    }
    if (user_len > 0 && r->headers[user_len - 1] != '\n') {
        if (!buf_append(head, "\r\n", 2, KUI_NET_MAX_HEADERS + KUI_NET_MAX_URL, "request is too large", err, err_len)) {
            return false;
        }
    }
    if (!header_named(r->headers, "user-agent")) {
        if (!buf_append(head, "User-Agent: Kestrel\r\n", 21, KUI_NET_MAX_HEADERS + KUI_NET_MAX_URL, "request is too large", err, err_len)) {
            return false;
        }
    }
    if (!header_named(r->headers, "accept")) {
        if (!buf_append(head, "Accept: */*\r\n", 13, KUI_NET_MAX_HEADERS + KUI_NET_MAX_URL, "request is too large", err, err_len)) {
            return false;
        }
    }
    if (body_len > 0 || ci_equals(method, "post") || ci_equals(method, "put") || ci_equals(method, "patch")) {
        char length[64];
        int m = snprintf(length, sizeof(length), "Content-Length: %zu\r\n", body_len);
        if (!buf_append(head, length, (size_t)m, KUI_NET_MAX_HEADERS + KUI_NET_MAX_URL, "request is too large", err, err_len)) {
            return false;
        }
    }
    return buf_append(head, "Connection: close\r\n\r\n", 21, KUI_NET_MAX_HEADERS + KUI_NET_MAX_URL,
                      "request is too large", err, err_len);
}

static bool parse_status_line(const unsigned char *data, size_t len, KuiNetResult *res, char *err, size_t err_len) {
    if (len < 12 || memcmp(data, "HTTP/", 5) != 0) {
        snprintf(err, err_len, "malformed HTTP response");
        return false;
    }
    size_t i = 5;
    while (i < len && data[i] != ' ') i++;
    if (i + 4 > len) {
        snprintf(err, err_len, "malformed HTTP response");
        return false;
    }
    i++;
    for (size_t k = 0; k < 3; k++) {
        if (!isdigit(data[i + k])) {
            snprintf(err, err_len, "malformed HTTP response");
            return false;
        }
    }
    res->status = (data[i] - '0') * 100 + (data[i + 1] - '0') * 10 + (data[i + 2] - '0');
    i += 3;
    if (i < len && data[i] != ' ') {
        snprintf(err, err_len, "malformed HTTP response");
        return false;
    }
    if (i < len) i++;
    size_t n = len - i;
    if (n > sizeof(res->status_text) - 1) n = sizeof(res->status_text) - 1;
    memcpy(res->status_text, data + i, n);
    res->status_text[n] = '\0';
    return true;
}

static bool contains_ci(const char *text, const char *lower) {
    size_t n = strlen(lower);
    size_t len = strlen(text);
    for (size_t i = 0; i + n <= len; i++) {
        if (ci_equal_n(text + i, lower, n)) return true;
    }
    return false;
}

static bool is_redirect_status(int status) {
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

/* Reads the status line, headers and body of one response. Interim 1xx responses
 * are skipped. The header block is kept as "name: value" lines, with folded
 * lines joined. */
static bool read_response(NetConn *c, bool head_request, KuiNetResult *res, char *err, size_t err_len) {
    NetBuf line = {NULL, 0, 0};
    NetBuf headers = {NULL, 0, 0};
    NetBuf body = {NULL, 0, 0};
    bool ok = false;
    size_t head_bytes = 0;
    for (;;) {
        headers.len = 0;
        if (!read_line(c, &line, KUI_NET_MAX_HEADERS, err, err_len)) goto done;
        if (!parse_status_line(line.data, line.len, res, err, err_len)) goto done;
        for (;;) {
            if (!read_line(c, &line, KUI_NET_MAX_HEADERS, err, err_len)) goto done;
            head_bytes += line.len + 2;
            if (head_bytes > KUI_NET_MAX_HEADERS) {
                snprintf(err, err_len, "response headers are too large");
                goto done;
            }
            if (line.len == 0) break;
            bool folded = (line.data[0] == ' ' || line.data[0] == '\t') && headers.len > 0;
            if (folded) {
                if (headers.len >= 2) headers.len -= 2;
                size_t start = 0;
                while (start < line.len && (line.data[start] == ' ' || line.data[start] == '\t')) start++;
                if (!buf_append(&headers, " ", 1, KUI_NET_MAX_HEADERS, "response headers are too large", err, err_len)) goto done;
                if (!buf_append(&headers, line.data + start, line.len - start, KUI_NET_MAX_HEADERS,
                                "response headers are too large", err, err_len)) goto done;
                if (!buf_append(&headers, "\r\n", 2, KUI_NET_MAX_HEADERS, "response headers are too large", err, err_len)) goto done;
                continue;
            }
            if (memchr(line.data, ':', line.len) == NULL) continue;
            if (!buf_append(&headers, line.data, line.len, KUI_NET_MAX_HEADERS, "response headers are too large", err, err_len)) goto done;
            if (!buf_append(&headers, "\r\n", 2, KUI_NET_MAX_HEADERS, "response headers are too large", err, err_len)) goto done;
        }
        if (res->status >= 100 && res->status < 200 && res->status != 101) continue;
        break;
    }
    /* Terminate the header block so the string helpers can read it. */
    if (!buf_append(&headers, "", 1, KUI_NET_MAX_HEADERS + 1, "response headers are too large", err, err_len)) goto done;
    headers.len--;
    const char *block = (const char *)headers.data;

    bool no_body = head_request || res->status == 204 || res->status == 304 ||
                   (res->status >= 100 && res->status < 200);
    if (!no_body) {
        char value[128];
        bool chunked = header_value(block, "transfer-encoding", value, sizeof(value)) &&
                       contains_ci(value, "chunked");
        bool has_length = false;
        size_t length = 0;
        if (!chunked && header_value(block, "content-length", value, sizeof(value))) {
            has_length = true;
            if (value[0] == '\0') {
                snprintf(err, err_len, "malformed Content-Length in the response");
                goto done;
            }
            for (const char *q = value; *q != '\0'; q++) {
                if (!isdigit((unsigned char)*q)) {
                    snprintf(err, err_len, "malformed Content-Length in the response");
                    goto done;
                }
                size_t digit = (size_t)(*q - '0');
                if (length > (KUI_NET_MAX_BODY - digit) / 10) {
                    snprintf(err, err_len, "response body is too large");
                    goto done;
                }
                length = length * 10 + digit;
            }
        }
        if (chunked) {
            if (!read_chunked(c, &body, err, err_len)) goto done;
        } else if (has_length) {
            if (!read_exact(c, &body, length, err, err_len)) goto done;
        } else {
            if (!read_until_eof(c, &body, err, err_len)) goto done;
        }
    }

    res->headers = (char *)headers.data;
    res->headers_length = headers.len;
    headers.data = NULL;
    if (body.len > 0) {
        res->body = body.data;
        res->body_length = body.len;
        body.data = NULL;
    }
    ok = true;
done:
    buf_free(&line);
    buf_free(&headers);
    buf_free(&body);
    return ok;
}

static bool perform_once(KuiNetRequest *r, const NetUrl *u, const char *method, const unsigned char *body,
                         size_t body_len, KuiNetResult *res, char *err, size_t err_len) {
    int fd = open_connection(r, u, err, err_len);
    if (fd < 0) return false;
    NetConn conn;
    conn.req = r;
    conn.fd = fd;
    conn.pos = 0;
    conn.len = 0;
    NetBuf head = {NULL, 0, 0};
    bool ok = build_head(r, u, method, body_len, &head, err, err_len) &&
              send_all(r, fd, head.data, head.len, err, err_len) &&
              (body_len == 0 || send_all(r, fd, body, body_len, err, err_len)) &&
              read_response(&conn, ci_equals(method, "head"), res, err, err_len);
    buf_free(&head);
    close(fd);
    return ok;
}

/* Runs the request, following redirects as the redirect mode allows. */
static void net_perform(KuiNetRequest *r) {
    KuiNetResult *res = &r->result;
    char err[sizeof(res->error)];
    char url[KUI_NET_MAX_URL];
    char next[KUI_NET_MAX_URL];
    char location[KUI_NET_MAX_URL];
    char method[32];
    snprintf(url, sizeof(url), "%s", r->url);
    snprintf(method, sizeof(method), "%s", r->method);
    const unsigned char *body = r->body;
    size_t body_len = r->body_length;
    int redirects = 0;
    if (!valid_method(method)) {
        set_error(res, "request method is not allowed");
        return;
    }
    if (!valid_request_headers(r->headers, err, sizeof(err))) {
        set_error(res, err);
        return;
    }
    for (;;) {
        NetUrl u;
        if (!parse_url(url, &u, err, sizeof(err))) {
            set_error(res, err);
            return;
        }
        KuiNetResult attempt;
        memset(&attempt, 0, sizeof(attempt));
        if (!perform_once(r, &u, method, body, body_len, &attempt, err, sizeof(err))) {
            kui_net_result_free(&attempt);
            set_error(res, err);
            return;
        }
        bool redirect = is_redirect_status(attempt.status) && r->redirect != KUI_NET_REDIRECT_MANUAL &&
                        header_value((const char *)attempt.headers, "location", location, sizeof(location));
        if (redirect) {
            if (r->redirect == KUI_NET_REDIRECT_ERROR) {
                kui_net_result_free(&attempt);
                set_error(res, "redirect is not allowed for this request");
                return;
            }
            if (redirects >= KUI_NET_MAX_REDIRECTS) {
                kui_net_result_free(&attempt);
                set_error(res, "too many redirects");
                return;
            }
            if (!resolve_location(&u, location, next, sizeof(next), err, sizeof(err))) {
                kui_net_result_free(&attempt);
                set_error(res, err);
                return;
            }
            if ((attempt.status == 303 && !ci_equals(method, "head")) ||
                ((attempt.status == 301 || attempt.status == 302) && ci_equals(method, "post"))) {
                snprintf(method, sizeof(method), "GET");
                body = NULL;
                body_len = 0;
            }
            snprintf(url, sizeof(url), "%s", next);
            redirects++;
            kui_net_result_free(&attempt);
            continue;
        }
        *res = attempt;
        snprintf(res->url, sizeof(res->url), "%s", u.text);
        res->redirects = redirects;
        res->transport_ok = true;
        return;
    }
}

#else /* _WIN32 */

/* Sockets are not wired up on Windows yet. The URL is still checked, so a
 * refused scheme keeps its own message. data: URLs never reach this path. */
static void net_perform(KuiNetRequest *r) {
    char err[sizeof(r->result.error)];
    NetUrl u;
    if (!parse_url(r->url, &u, err, sizeof(err))) {
        set_error(&r->result, err);
        return;
    }
    set_error(&r->result, "networking is not available on Windows yet");
}

#endif /* _WIN32 */
