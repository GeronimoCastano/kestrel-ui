/* Pictures with an address load from a loopback server: the image is ready once its file is here, one
 * address is asked for once, a missing picture stays missing, and a file that never ends is stopped. */
#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <sys/socket.h>
#include <unistd.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static char picture[65536];
static size_t picture_size;
static atomic_int asked_ok, asked_gone, asked_slow, asked_endless, endless_ended;

static void *answer(void *argument) {
    int visitor = (int)(intptr_t)argument;
    char request[4096] = "";
    size_t seen = 0;
    while (seen < sizeof(request) - 1 && strstr(request, "\r\n\r\n") == NULL) {
        ssize_t got = recv(visitor, request + seen, sizeof(request) - 1 - seen, 0);
        if (got <= 0) break;
        seen += (size_t)got;
        request[seen] = '\0';
    }
    char head[256];
    bool slow = strncmp(request, "GET /slow", 9) == 0;
    if (slow || strncmp(request, "GET /ok.png", 11) == 0) {
        if (slow) asked_slow++, usleep(300000);
        else asked_ok++;
        int n = snprintf(head, sizeof(head),
                         "HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nCache-Control: max-age=600\r\n"
                         "Content-Length: %zu\r\nConnection: close\r\n\r\n", picture_size);
        send(visitor, head, (size_t)n, 0);
        send(visitor, picture, picture_size, 0);
    } else if (strncmp(request, "GET /endless", 12) == 0) {
        asked_endless++;
        const char *start = "HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nConnection: close\r\n\r\n";
        send(visitor, start, strlen(start), 0);
        static const char zeros[65536];
        while (send(visitor, zeros, sizeof(zeros), 0) > 0) {}
        endless_ended++;
    } else {
        asked_gone++;
        const char *gone = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send(visitor, gone, strlen(gone), 0);
    }
    close(visitor);
    return NULL;
}

static void *serve(void *argument) {
    int server = (int)(intptr_t)argument;
    for (;;) {
        int visitor = accept(server, NULL, NULL);
        if (visitor < 0) return NULL;
        pthread_t thread;
        if (pthread_create(&thread, NULL, answer, (void *)(intptr_t)visitor) == 0) pthread_detach(thread);
        else close(visitor);
    }
}

static void frame(KuiApp app, const char *ok, const char *gone, const char *endless) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    const char *const paths[] = {ok, ok, gone, endless};
    const char *const keys[] = {"a", "b", "gone", "endless"};
    for (int i = 0; i < 4; i++) {
        KuiNode node = kui_node(app, KUI_IMAGE, root, keys[i]);
        kui_node_f32(app, node, KUI_PROP_WIDTH, 40);
        kui_node_f32(app, node, KUI_PROP_HEIGHT, 40);
        kui_node_image(app, node, paths[i], 0);
    }
    kui_frame_end(app);
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    FILE *file = fopen(argc > 1 ? argv[1] : "engine/tests/data/held-sideways.png", "rb");
    if (file == NULL) return 1;
    picture_size = fread(picture, 1, sizeof(picture), file);
    fclose(file);
    CHECK(picture_size > 0 && picture_size < sizeof(picture));
    /* A folder of its own, so an earlier run answers nothing. */
    char folder[] = "/tmp/kui-pictures-XXXXXX";
    CHECK(mkdtemp(folder) != NULL);
    setenv("TMPDIR", folder, 1);
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_HTTP_LIVE", "1", 1);

    int server = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t size = sizeof(address);
    CHECK(bind(server, (struct sockaddr *)&address, size) == 0 && listen(server, 8) == 0);
    CHECK(getsockname(server, (struct sockaddr *)&address, &size) == 0);
    pthread_t thread;
    CHECK(pthread_create(&thread, NULL, serve, (void *)(intptr_t)server) == 0);
    pthread_detach(thread);
    char ok[128], gone[128], endless[128];
    snprintf(ok, sizeof(ok), "http://127.0.0.1:%d/ok.png", ntohs(address.sin_port));
    snprintf(gone, sizeof(gone), "http://127.0.0.1:%d/gone.png", ntohs(address.sin_port));
    snprintf(endless, sizeof(endless), "http://127.0.0.1:%d/endless.png", ntohs(address.sin_port));

    KuiApp app = kui_app_create("pictures", 320, 200, KUI_APP_HEADLESS);
    if (app == 0) return 1;
    CHECK(kui_image_ready(app, "covers/album.jpg"));
    CHECK(!kui_image_ready(app, ok));
    for (int tick = 0; tick < 2000 && !(kui_image_ready(app, ok) && asked_gone > 0 && endless_ended > 0); tick++) {
        frame(app, ok, gone, endless);
        usleep(5000);
    }
    CHECK(kui_image_ready(app, ok) && asked_ok == 1);
    CHECK(!kui_image_ready(app, gone) && asked_gone == 1);
    CHECK(!kui_image_ready(app, endless) && asked_endless == 1 && endless_ended == 1);
    for (int i = 0; i < 20; i++) frame(app, ok, gone, endless);
    CHECK(asked_ok == 1 && asked_gone == 1 && asked_endless == 1);
    /* A window closes while its picture is on its way: another one asks for it at once. */
    char slow[128];
    snprintf(slow, sizeof(slow), "http://127.0.0.1:%d/slow.png", ntohs(address.sin_port));
    KuiApp window = kui_window_open(app, "second", "Second", 200, 200, 0);
    CHECK(window != 0);
    for (int tick = 0; tick < 200 && asked_slow == 0; tick++) {
        frame(window, slow, gone, gone);
        usleep(5000);
    }
    CHECK(asked_slow == 1 && !kui_image_ready(app, slow));
    kui_app_destroy(window);
    for (int tick = 0; tick < 400 && !kui_image_ready(app, slow); tick++) {
        frame(app, slow, gone, gone);
        usleep(5000);
    }
    CHECK(kui_image_ready(app, slow) && asked_slow == 2);
    /* An app may end while a picture is still on its way. */
    kui_app_destroy(app);
    app = kui_app_create("pictures", 320, 200, KUI_APP_HEADLESS);
    if (app == 0) return 1;
    for (int tick = 0; tick < 2000 && asked_endless < 2; tick++) {
        frame(app, ok, gone, endless);
        usleep(5000);
    }
    CHECK(asked_endless == 2);
    /* The file of the first app is on disk, so nobody asks again. */
    CHECK(kui_image_ready(app, ok) && asked_ok == 1);
    kui_app_destroy(app);
    close(server);
    char command[128];
    snprintf(command, sizeof(command), "rm -rf %s", folder);
    CHECK(system(command) == 0);
    if (failures == 0) printf("pictures ok\n");
    return failures == 0 ? 0 : 1;
}
