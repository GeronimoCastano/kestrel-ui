#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* strcasestr */
#endif
/* The engine's HTTP client sends a request to its own loopback listener: the listener sees the
 * redirect target, the client gets the listener's reply, and a closed port fails with status 0. */
#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static int read_body(KuiApp app, int id, char *out, int cap) {
    int length = kui_http_length(app, id);
    int i = 0;
    for (; i < length && i < cap - 1; i++) out[i] = (char)kui_http_byte(app, id, i);
    out[i] = '\0';
    return length;
}

static int read_header(KuiApp app, int id, const char *name, char *out, int cap) {
    int length = kui_http_header_length(app, id, name);
    int i = 0;
    for (; i < length && i < cap - 1; i++) out[i] = (char)kui_http_header_byte(app, id, name, i);
    out[i] = '\0';
    return length;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("http", 320, 200, KUI_APP_HEADLESS);
    if (app == 0) return 1;

    /* Headless runs stay offline. */
    int offline = kui_http_request(app, "GET", "https://example.com/", "", NULL, NULL, NULL, 9);
    CHECK(offline > 0 && kui_http_status(app, offline) == 0);
    kui_http_free(app, offline);

    setenv("KUI_HTTP_LIVE", "1", 1);
    const int port = 43987;
    CHECK(kui_loopback_start(app, port, 7, "<p>Signed in</p>"));
    CHECK(kui_loopback_port(app) == port);
    /* A second app learns at once that the port is taken, and can ask for a free one. */
    KuiApp other = kui_app_create("other", 320, 200, KUI_APP_HEADLESS);
    int taken = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t size = sizeof(address);
    CHECK(bind(taken, (struct sockaddr *)&address, size) == 0 && listen(taken, 1) == 0);
    CHECK(getsockname(taken, (struct sockaddr *)&address, &size) == 0);
    CHECK(!kui_loopback_start(other, ntohs(address.sin_port), 7, ""));
    CHECK(kui_loopback_port(other) == 0);
    close(taken);
    kui_app_destroy(other);
    CHECK(kui_loopback_start(app, 0, 7, "") && kui_loopback_port(app) > 0);
    CHECK(kui_loopback_start(app, port, 7, "<p>Signed in</p>"));
    char url[128];
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/callback?code=abc&state=xyz", port);
    int id = kui_http_request(app, "GET", url, "Accept: text/html\nX-Test: 1", NULL, NULL, NULL, 8);
    int closed = kui_http_request(app, "GET", "http://127.0.0.1:1/", "", NULL, NULL, NULL, 10);
    CHECK(id > 0 && closed > 0);
    bool got_redirect = false, got_response = false, got_closed = false;
    for (int tick = 0; tick < 1000 && !(got_redirect && got_response && got_closed); tick++) {
        while (kui_event_poll(app, 10)) {
            if (!kui_event_is(app, KUI_EVENT_WORKER)) continue;
            if (kui_event_msg(app) == 7) got_redirect = true;
            if (kui_event_msg(app) == 8 && kui_event_http(app) == id) got_response = true;
            if (kui_event_msg(app) == 10 && kui_event_http(app) == closed) got_closed = true;
        }
    }
    CHECK(got_redirect && got_response && got_closed);
    CHECK(kui_http_failure(app, id) == KUI_FAILURE_NONE);
#if !defined(_WIN32)
    CHECK(kui_http_failure(app, closed) == KUI_FAILURE_REFUSED);
#endif
    char target[256];
    int length = kui_loopback_length(app);
    for (int i = 0; i < length && i < 255; i++) target[i] = (char)kui_loopback_byte(app, i);
    target[length < 255 ? length : 255] = '\0';
    CHECK(strcmp(target, "/callback?code=abc&state=xyz") == 0);
    char body[256];
    CHECK(kui_http_status(app, id) == 200);
    read_body(app, id, body, sizeof(body));
    CHECK(strcmp(body, "<p>Signed in</p>") == 0);
    CHECK(kui_http_received(app, id) == (double)strlen(body));
    char header[256];
    CHECK(read_header(app, id, "content-type", header, sizeof(header)) ==
          (int)strlen("text/html; charset=utf-8"));
    CHECK(strcmp(header, "text/html; charset=utf-8") == 0);
    // Names do not depend on case, and a value's surrounding whitespace is not part of it.
    CHECK(read_header(app, id, "Content-Type", header, sizeof(header)) ==
          (int)strlen("text/html; charset=utf-8"));
    CHECK(kui_http_header_length(app, id, "retry-after") == 0);
    CHECK(kui_http_header_byte(app, id, "retry-after", 0) == -1);
    CHECK(kui_http_status(app, closed) == 0);
    /* An empty name gives every line. */
    CHECK(kui_http_header_length(app, id, "") > kui_http_header_length(app, id, "content-type"));
    CHECK(kui_http_header_length(app, closed, "") == 0);
    kui_http_free(app, id);
    kui_http_free(app, closed);
    CHECK(kui_http_status(app, id) == 0 && kui_http_length(app, id) == 0);
    CHECK(kui_http_header_length(app, id, "content-type") == 0);
    /* Every header line arrives, however the lines end. */
    int server = socket(AF_INET, SOCK_STREAM, 0);
    address.sin_port = 0;
    CHECK(bind(server, (struct sockaddr *)&address, size) == 0 && listen(server, 1) == 0);
    CHECK(getsockname(server, (struct sockaddr *)&address, &size) == 0);
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/", ntohs(address.sin_port));
    int asked = kui_http_request(app, "GET", url, "X-One: 1\r\nX-Two: 2\nX-Three: 3\r\n", NULL, NULL, NULL, 11);
    int visitor = accept(server, NULL, NULL);
    char request[4096] = "";
    size_t seen = 0;
    while (seen < sizeof(request) - 1 && strstr(request, "\r\n\r\n") == NULL) {
        ssize_t got = recv(visitor, request + seen, sizeof(request) - 1 - seen, 0);
        if (got <= 0) break;
        seen += (size_t)got;
        request[seen] = '\0';
    }
    CHECK(strcasestr(request, "\r\nX-One: 1\r\n") != NULL);
    CHECK(strcasestr(request, "\r\nX-Two: 2\r\n") != NULL);
    CHECK(strcasestr(request, "\r\nX-Three: 3\r\n") != NULL);
    close(visitor);
    close(server);
    kui_http_free(app, asked);
    /* A pin that no certificate can match ends the request at once, also for an address without TLS. */
    const char *digest = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    int unreadable = kui_http_request(app, "GET", "https://127.0.0.1:1/", "", NULL, NULL, "ba:78", 13);
    int unencrypted = kui_http_request(app, "GET", "http://127.0.0.1:1/", "", NULL, NULL, digest, 13);
    CHECK(kui_http_status(app, unreadable) == 0 && kui_http_status(app, unencrypted) == 0);
    kui_http_free(app, unreadable);
    kui_http_free(app, unencrypted);
    /* A test that serves answers the requests itself. */
    setenv("KUI_HEADLESS", "1", 1);
    unsetenv("KUI_HTTP_LIVE");
    kui_test_serve(true);
    int served = kui_http_request(app, "GET", "https://example.org/", "", NULL, NULL, NULL, 12);
    CHECK(kui_http_status(app, served) == -1);
    CHECK(kui_test_answer(app, served, 201, "X-One: 1", "made"));
    CHECK(kui_http_status(app, served) == 201);
    CHECK(read_header(app, served, "x-one", header, sizeof(header)) == 1);
    read_body(app, served, body, sizeof(body));
    CHECK(strcmp(body, "made") == 0);
    CHECK(!kui_test_answer(app, served, 200, "", "again"));
    kui_http_free(app, served);
    /* The app gave this one up, so the answer goes nowhere. */
    int dropped = kui_http_request(app, "GET", "https://example.org/", "", NULL, NULL, NULL, 12);
    kui_http_free(app, dropped);
    CHECK(kui_test_answer(app, dropped, 200, "", "late"));
    CHECK(!kui_test_answer(app, dropped, 200, "", "late"));
    kui_test_serve(false);
    int refused = kui_http_request(app, "GET", "https://example.org/", "", NULL, NULL, NULL, 12);
    CHECK(kui_http_status(app, refused) == 0);
    kui_http_free(app, refused);
    kui_loopback_stop(app);
    kui_app_destroy(app);
    if (failures == 0) printf("http ok\n");
    return failures == 0 ? 0 : 1;
}
