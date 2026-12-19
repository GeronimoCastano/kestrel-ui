/* KUI_LIVE: an editor drives a hidden app through standard input and reads its frames from a pipe. */
#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static int input;  /* the test writes the app's input here */
static int output; /* and reads its messages here */
static char header[4096];
static unsigned char pixels[64 * 32 * 4];
static int clicks;
static unsigned int key_up;

static void say(const char *line) {
    size_t length = strlen(line);
    CHECK(write(input, line, length) == (ssize_t)length);
}

/* Reads one message, with the pixels that follow a frame. */
static int receive(void) {
    size_t used = 0;
    while (used + 1 < sizeof(header) && read(output, header + used, 1) == 1 && header[used] != '\n') used++;
    header[used] = '\0';
    const char *field = strstr(header, "\"bytes\":");
    int bytes = field != NULL ? atoi(field + 8) : 0;
    CHECK(bytes <= (int)sizeof(pixels));
    for (int at = 0; at < bytes;) {
        ssize_t count = read(output, pixels + at, (size_t)(bytes - at));
        if (count <= 0) return -1;
        at += (int)count;
    }
    return bytes;
}

/* 64 x 32: a button on the left half. Its colour follows the number of clicks. */
static void frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 64.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 32.0);
    kui_node_color(app, root, KUI_PROP_FILL, 0x000000FFu);
    KuiNode target = kui_node(app, KUI_BOX, root, "target");
    kui_node_f32(app, target, KUI_PROP_WIDTH, 32.0);
    kui_node_f32(app, target, KUI_PROP_HEIGHT, 16.0);
    kui_node_color(app, target, KUI_PROP_FILL, clicks % 2 ? 0x00FF00FFu : 0xFF0000FFu);
    kui_node_msg(app, target, 1);
    kui_frame_end(app);
}

/* Handles input until `count` events other than empty ones arrived, as an app's loop does. */
static void handle(KuiApp app, int count) {
    while (count > 0 && kui_app_wait_event(app)) {
        if (!kui_event_is(app, KUI_EVENT_NONE)) count--;
        if (kui_event_is(app, KUI_EVENT_KEY_UP)) key_up = (unsigned int)kui_event_key(app);
        if (kui_event_activated(app)) clicks++;
        if (kui_event_is(app, KUI_EVENT_NONE)) frame(app);
    }
}

int main(void) {
    int in[2], out[2];
    if (pipe(in) != 0 || pipe(out) != 0) return 1;
    dup2(in[0], 0);
    input = in[1];
    output = out[0];
    char number[16];
    snprintf(number, sizeof(number), "%d", out[1]);
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_LIVE", number, 1);
    unsetenv("KUI_SCALE");
    KuiApp app = kui_app_create("live", 64, 32, 0);
    CHECK(app != 0);
    if (app == 0) return 1;
    /* An app that asks gets the answer a window would give, so it takes its normal path. */
    CHECK(!kui_app_headless(app));

    frame(app);
    CHECK(receive() == 64 * 32 * 4);
    CHECK(strstr(header, "\"rects\":[[0,0,64,32]]") != NULL);
    CHECK(pixels[0] == 0xFF && pixels[1] == 0x00 && pixels[3] == 0xFF);
    say("{\"type\":\"ack\"}\n");

    /* The pointer reaches the button: the same pixels, another cursor. */
    say("{\"type\":\"pointer_move\",\"x\":8,\"y\":8}\n");
    handle(app, 1);
    frame(app);
    CHECK(receive() == 0);
    CHECK(strstr(header, "\"cursor\":\"pointer\"") != NULL);
    say("{\"type\":\"ack\"}\n");

    /* A click changes the button, and only its pixels are sent. */
    say("{\"type\":\"pointer_down\",\"x\":8,\"y\":8}\n{\"type\":\"pointer_up\",\"x\":8,\"y\":8}\n");
    handle(app, 2);
    CHECK(clicks == 1);
    frame(app);
    /* The GPU path softens the edge across one more pixel. */
    int changed = receive();
    CHECK(changed >= 32 * 16 * 4 && changed <= 33 * 17 * 4);
    CHECK(strstr(header, "\"rects\":[[0,0,3") != NULL);
    CHECK(pixels[0] == 0x00 && pixels[1] == 0xFF);
    say("{\"type\":\"ack\"}\n");

    /* The pointer leaves, and a key release arrives as one. */
    say("{\"type\":\"pointer_leave\"}\n{\"type\":\"key_up\",\"key\":97}\n");
    handle(app, 2);
    CHECK(key_up == 97);
    frame(app);
    receive();
    CHECK(strstr(header, "\"cursor\":\"default\"") != NULL);
    say("{\"type\":\"ack\"}\n");

    /* A replay draws each step and shows only the state it ends in. */
    say("{\"type\":\"replay\"}\n{\"type\":\"click\",\"x\":8,\"y\":8}\n{\"type\":\"wait\",\"frames\":3}\n"
        "{\"type\":\"click\",\"x\":8,\"y\":8}\n{\"type\":\"wait\",\"frames\":3}\n{\"type\":\"click\",\"x\":8,\"y\":8}\n"
        "{\"type\":\"replay_end\"}\n");
    handle(app, 6);
    CHECK(clicks == 4);
    CHECK(kui_app_wait_event(app));
    receive();
    CHECK(strcmp(header, "{\"type\":\"replayed\"}") == 0);
    frame(app);
    CHECK(receive() == 64 * 32 * 4);
    CHECK(pixels[0] == 0xFF && pixels[1] == 0x00);
    say("{\"type\":\"ack\"}\n");

    /* The tree describes the frame that follows the request. */
    say("{\"type\":\"tree\"}\n");
    CHECK(kui_app_wait_event(app));
    frame(app);
    receive();
    CHECK(strncmp(header, "{\"type\":\"tree\",\"tree\":{", 23) == 0);
    CHECK(strstr(header, "\"target\"") != NULL);
    CHECK(strcmp(header + strlen(header) - 3, "]}}") == 0);

    /* A resize gives the app a frame of the new size, drawn at its own scale. */
    say("{\"type\":\"resize\",\"width\":40,\"height\":24}\n");
    handle(app, 1);
    frame(app);
    CHECK(receive() == 40 * 24 * 4);
    CHECK(strstr(header, "\"size\":[40,24]") != NULL);
    CHECK(pixels[(15 * 40 + 8) * 4] == 0xFF && pixels[(18 * 40 + 8) * 4] == 0x00);
    say("{\"type\":\"ack\"}\n");

    /* Closing the input ends the app. */
    close(in[1]);
    CHECK(!kui_app_wait_event(app));
    CHECK(!kui_app_running(app));
    kui_app_destroy(app);
    if (failures == 0) printf("live tests passed\n");
    return failures != 0;
}
