/* Loopback tests for the HTTP transport in js_net.c. A server thread answers on
 * 127.0.0.1, so no test needs the network. The transport has no socket code on
 * Windows yet, so the Windows build only reports that it ran nothing. */
#include "js_net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32

int main(void) {
    printf("js net tests skipped on Windows\n");
    return 0;
}

#else

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

/* ---- loopback server ----------------------------------------------------- */

typedef struct Server {
    int fd;
    int port;
    int stop;
    pthread_t thread;
} Server;

static void send_bytes(int fd, const char *data, size_t n) {
    while (n > 0) {
        ssize_t w = send(fd, data, n, 0);
        if (w <= 0) return;
        data += w;
        n -= (size_t)w;
    }
}

/* Answers that need no request data. */
static const struct Route {
    const char *path;
    const char *response;
} routes[] = {
    {"/len", "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 5\r\n\r\nhello"},
    {"/chunked", "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n"},
    {"/redirect", "HTTP/1.1 302 Found\r\nLocation: /len\r\nContent-Length: 0\r\n\r\n"},
    {"/redirect-chain", "HTTP/1.1 301 Moved Permanently\r\nLocation: /redirect\r\nContent-Length: 0\r\n\r\n"},
    {"/interim", "HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok"},
    {"/folded", "HTTP/1.1 200 OK\r\nX-Long: a\r\n b\r\nContent-Length: 0\r\n\r\n"},
    {"/until-close", "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\nuntil-close"},
    {"/status", "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n"},
    {"/truncated", "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc"},
    {"/huge-length", "HTTP/1.1 200 OK\r\nContent-Length: 99999999999\r\n\r\n"},
    {"/slow", "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n"},
};

static void reply_bytes(int fd, const char *data, size_t n) {
    char line[96];
    int m = snprintf(line, sizeof(line), "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\n\r\n", n);
    send_bytes(fd, line, (size_t)m);
    send_bytes(fd, data, n);
}

static void answer(int fd, const char *path, const char *head, size_t head_len,
                   const char *body, size_t body_len) {
    if (strcmp(path, "/headers") == 0) {
        reply_bytes(fd, head, head_len);
        return;
    }
    if (strcmp(path, "/echo") == 0) {
        reply_bytes(fd, body, body_len);
        return;
    }
    if (strcmp(path, "/many-headers") == 0) {
        static const char prefix[] = "HTTP/1.1 200 OK\r\nX-Big: ";
        size_t fill = 70000;
        size_t total = sizeof(prefix) - 1 + fill + 4;
        char *buf = malloc(total);
        if (buf == NULL) return;
        memcpy(buf, prefix, sizeof(prefix) - 1);
        memset(buf + sizeof(prefix) - 1, 'a', fill);
        memcpy(buf + sizeof(prefix) - 1 + fill, "\r\n\r\n", 4);
        send_bytes(fd, buf, total);
        free(buf);
        return;
    }
    if (strcmp(path, "/slow") == 0) sleep(1);
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        if (strcmp(routes[i].path, path) == 0) {
            send_bytes(fd, routes[i].response, strlen(routes[i].response));
            return;
        }
    }
    const char *missing = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n";
    send_bytes(fd, missing, strlen(missing));
}

static void *serve(void *arg) {
    Server *server = arg;
    for (;;) {
        int fd = accept(server->fd, NULL, NULL);
        if (fd < 0) {
            if (__atomic_load_n(&server->stop, __ATOMIC_SEQ_CST)) break;
            continue;
        }
        if (__atomic_load_n(&server->stop, __ATOMIC_SEQ_CST)) {
            close(fd);
            break;
        }
        char req[4096];
        size_t len = 0;
        const char *end = NULL;
        while (end == NULL && len < sizeof(req) - 1) {
            ssize_t n = recv(fd, req + len, sizeof(req) - 1 - len, 0);
            if (n <= 0) break;
            len += (size_t)n;
            req[len] = '\0';
            end = strstr(req, "\r\n\r\n");
        }
        req[len] = '\0';
        if (end != NULL) {
            size_t head_len = (size_t)(end - req) + 4;
            const char *length_field = strstr(req, "Content-Length: ");
            size_t wanted = length_field != NULL ? (size_t)strtoul(length_field + 16, NULL, 10) : 0;
            while (len - head_len < wanted && len < sizeof(req) - 1) {
                ssize_t n = recv(fd, req + len, sizeof(req) - 1 - len, 0);
                if (n <= 0) break;
                len += (size_t)n;
            }
            req[len] = '\0';
            size_t body_len = len - head_len < wanted ? len - head_len : wanted;
            char path[256] = "/";
            const char *sp1 = strchr(req, ' ');
            const char *sp2 = sp1 != NULL ? strchr(sp1 + 1, ' ') : NULL;
            if (sp2 != NULL && (size_t)(sp2 - sp1 - 1) < sizeof(path)) {
                size_t plen = (size_t)(sp2 - sp1 - 1);
                memcpy(path, sp1 + 1, plen);
                path[plen] = '\0';
            }
            answer(fd, path, req, head_len, req + head_len, body_len);
        }
        close(fd);
    }
    return NULL;
}

static bool server_start(Server *server) {
    memset(server, 0, sizeof(*server));
    server->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server->fd < 0) return false;
    int one = 1;
    setsockopt(server->fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(server->fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) return false;
    if (listen(server->fd, 16) != 0) return false;
    socklen_t size = sizeof(addr);
    if (getsockname(server->fd, (struct sockaddr *)&addr, &size) != 0) return false;
    server->port = ntohs(addr.sin_port);
    return pthread_create(&server->thread, NULL, serve, server) == 0;
}

static void server_stop(Server *server) {
    __atomic_store_n(&server->stop, 1, __ATOMIC_SEQ_CST);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd >= 0) {
        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons((unsigned short)server->port);
        connect(fd, (struct sockaddr *)&addr, sizeof(addr));
        close(fd);
    }
    pthread_join(server->thread, NULL);
    close(server->fd);
}

/* ---- helpers ------------------------------------------------------------- */

static void url_for(char *out, size_t cap, int port, const char *path) {
    snprintf(out, cap, "http://127.0.0.1:%d%s", port, path);
}

static KuiNetSpec get_spec(const char *url, KuiNetRedirect mode, const char *headers) {
    KuiNetSpec spec;
    memset(&spec, 0, sizeof(spec));
    spec.method = "GET";
    spec.url = url;
    spec.headers = headers;
    spec.redirect = mode;
    return spec;
}

static void reset(KuiNetResult *res) {
    memset(res, 0, sizeof(*res));
}

/* Starts a request and waits for its result. Returns false if it never finishes. */
static bool fetch_spec(const KuiNetSpec *spec, KuiNetResult *out) {
    KuiNetRequest *r = kui_net_start(spec);
    if (r == NULL) return false;
    for (int i = 0; i < 15000 && !kui_net_finished(r); i++) usleep(1000);
    if (!kui_net_finished(r)) {
        kui_net_abandon(r);
        return false;
    }
    kui_net_take(r, out);
    return true;
}

static bool body_is(const KuiNetResult *res, const char *text) {
    size_t n = strlen(text);
    return res->body != NULL && res->body_length == n && memcmp(res->body, text, n) == 0;
}

static bool body_contains(const KuiNetResult *res, const char *text) {
    if (res->body == NULL) return false;
    char *copy = malloc(res->body_length + 1);
    if (copy == NULL) return false;
    memcpy(copy, res->body, res->body_length);
    copy[res->body_length] = '\0';
    bool found = strstr(copy, text) != NULL;
    free(copy);
    return found;
}

static bool ends_with(const char *text, const char *suffix) {
    size_t n = strlen(text);
    size_t m = strlen(suffix);
    return n >= m && strcmp(text + n - m, suffix) == 0;
}

/* ---- tests --------------------------------------------------------------- */

static void test_data_urls(void) {
    KuiNetResult res;

    KuiNetSpec hi = get_spec("data:text/plain;base64,aGk=", KUI_NET_REDIRECT_FOLLOW, NULL);
    KuiNetRequest *r = kui_net_start(&hi);
    CHECK(r != NULL);
    if (r != NULL) {
        CHECK(kui_net_finished(r));   /* data: URLs settle before kui_net_start returns */
        kui_net_take(r, &res);
        CHECK(res.transport_ok && res.status == 200);
        CHECK(body_is(&res, "hi"));
        CHECK(strstr(res.headers, "Content-Type: text/plain") != NULL);
        kui_net_result_free(&res);
    }

    struct { const char *url; const char *body; } cases[] = {
        {"data:,x#fragment", "x"},
        {"data:,a%20b%zz", "a b%zz"},
        {"data:text/plain;charset=utf-8,%E2%82%AC", "\xe2\x82\xac"},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        KuiNetSpec spec = get_spec(cases[i].url, KUI_NET_REDIRECT_FOLLOW, NULL);
        reset(&res);
        CHECK(fetch_spec(&spec, &res));
        CHECK(res.transport_ok && body_is(&res, cases[i].body));
        kui_net_result_free(&res);
    }

    KuiNetSpec empty = get_spec("data:,", KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&empty, &res));
    CHECK(res.transport_ok && res.body == NULL && res.body_length == 0);
    kui_net_result_free(&res);

    KuiNetSpec bad64 = get_spec("data:text/html;base64,@@@", KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&bad64, &res));
    CHECK(!res.transport_ok && strstr(res.error, "base64") != NULL);
    kui_net_result_free(&res);

    KuiNetSpec nocomma = get_spec("data:text/plain", KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&nocomma, &res));
    CHECK(!res.transport_ok && strstr(res.error, "invalid data URL") != NULL);
    kui_net_result_free(&res);
}

static void expect_failure(const char *method, const char *url, const char *headers, const char *message) {
    KuiNetSpec spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, headers);
    spec.method = method;
    KuiNetResult res;
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(!res.transport_ok);
    CHECK(strstr(res.error, message) != NULL);
    kui_net_result_free(&res);
}

static void test_request_rules(void) {
    expect_failure("GET", "ftp://127.0.0.1/", NULL, "unsupported URL scheme");
    expect_failure("GET", "https://127.0.0.1/", NULL, "https is not supported yet");
    expect_failure("GET", "file:///etc/hosts", NULL, "file: URLs are not supported");
    expect_failure("GET", "http://user@127.0.0.1/", NULL, "URLs with credentials are not supported");
    expect_failure("CONNECT", "http://127.0.0.1/", NULL, "request method is not allowed");
    expect_failure("GET", "http://127.0.0.1/", "Host: evil\r\n", "forbidden request header");

    char long_url[2200];
    memcpy(long_url, "http://127.0.0.1/", 17);
    memset(long_url + 17, 'a', 2100);
    long_url[17 + 2100] = '\0';
    expect_failure("GET", long_url, NULL, "URL is longer than 2048 bytes");

    static const unsigned char dummy[1] = {0};
    KuiNetSpec big = get_spec("http://127.0.0.1/", KUI_NET_REDIRECT_FOLLOW, NULL);
    big.method = "POST";
    big.body = dummy;
    big.body_length = KUI_NET_MAX_BODY + 1;
    KuiNetRequest *r = kui_net_start(&big);   /* refused before any socket is opened */
    CHECK(r != NULL);
    if (r != NULL) {
        KuiNetResult res;
        kui_net_take(r, &res);
        CHECK(!res.transport_ok && strstr(res.error, "request body is too large") != NULL);
        kui_net_result_free(&res);
    }
}

static void test_loopback(const Server *server) {
    char url[256];
    KuiNetResult res;
    KuiNetSpec spec;

    url_for(url, sizeof(url), server->port, "/len");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && res.status == 200);
    CHECK(strcmp(res.status_text, "OK") == 0);
    CHECK(body_is(&res, "hello"));
    CHECK(strstr(res.headers, "Content-Type: text/plain") != NULL);
    CHECK(strcmp(res.url, url) == 0 && res.redirects == 0);
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/chunked");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && res.status == 200 && body_is(&res, "hello world"));
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/redirect");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && res.status == 200 && res.redirects == 1);
    CHECK(ends_with(res.url, "/len") && body_is(&res, "hello"));
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/redirect-chain");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && res.status == 200 && res.redirects == 2 && body_is(&res, "hello"));
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/redirect");
    spec = get_spec(url, KUI_NET_REDIRECT_ERROR, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(!res.transport_ok && strstr(res.error, "redirect") != NULL);
    kui_net_result_free(&res);

    spec = get_spec(url, KUI_NET_REDIRECT_MANUAL, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && res.status == 302 && res.redirects == 0);
    CHECK(strstr(res.headers, "Location: /len") != NULL);
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/interim");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && res.status == 200 && body_is(&res, "ok"));
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/folded");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && strstr(res.headers, "X-Long: a b") != NULL);
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/until-close");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && body_is(&res, "until-close"));
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/status");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && res.status == 404 && strcmp(res.status_text, "Not Found") == 0);
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/len");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    spec.method = "HEAD";
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && res.status == 200 && res.body == NULL && res.body_length == 0);
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/truncated");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(!res.transport_ok && strstr(res.error, "ended early") != NULL);
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/huge-length");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(!res.transport_ok && strstr(res.error, "too large") != NULL);
    kui_net_result_free(&res);

    url_for(url, sizeof(url), server->port, "/many-headers");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(!res.transport_ok && strstr(res.error, "too large") != NULL);
    kui_net_result_free(&res);

    /* The request carries our default headers and the caller's header. */
    url_for(url, sizeof(url), server->port, "/headers");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, "X-Probe: 1\r\n");
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && res.status == 200);
    CHECK(body_contains(&res, "X-Probe: 1"));
    CHECK(body_contains(&res, "User-Agent: Kestrel"));
    CHECK(body_contains(&res, "Connection: close"));
    CHECK(body_contains(&res, "Host: 127.0.0.1:"));
    kui_net_result_free(&res);

    /* A POST body reaches the server intact. */
    url_for(url, sizeof(url), server->port, "/echo");
    spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    spec.method = "POST";
    spec.body = (const unsigned char *)"abc";
    spec.body_length = 3;
    reset(&res);
    CHECK(fetch_spec(&spec, &res));
    CHECK(res.transport_ok && res.status == 200 && body_is(&res, "abc"));
    kui_net_result_free(&res);
}

static void test_abandon(const Server *server) {
    char url[256];
    url_for(url, sizeof(url), server->port, "/slow");
    KuiNetSpec spec = get_spec(url, KUI_NET_REDIRECT_FOLLOW, NULL);
    KuiNetRequest *r = kui_net_start(&spec);
    CHECK(r != NULL);
    if (r != NULL) {
        usleep(100000);
        kui_net_abandon(r);   /* returns at once; the worker sees the cancel flag and frees itself */
    }

    KuiNetSpec data = get_spec("data:,gone", KUI_NET_REDIRECT_FOLLOW, NULL);
    KuiNetRequest *d = kui_net_start(&data);
    CHECK(d != NULL && kui_net_finished(d));
    kui_net_abandon(d);       /* a finished request is freed here */
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);   /* a closed socket must not kill the test */
    test_data_urls();
    test_request_rules();
    Server server;
    if (!server_start(&server)) {
        fprintf(stderr, "could not start the loopback server\n");
        return 1;
    }
    test_loopback(&server);
    test_abandon(&server);
    usleep(200000);             /* let the cancelled worker finish before the process exits */
    server_stop(&server);
    if (failures != 0) return 1;
    printf("js net tests passed\n");
    return 0;
}

#endif /* _WIN32 */
