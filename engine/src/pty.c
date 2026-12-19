#include "kui/kui.h"
#include "internal.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__linux__) || (defined(__APPLE__) && !TARGET_OS_IPHONE)
#define KUI_HAVE_PTY 1
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <util.h>
#else
#include <pty.h>
#endif
#else
#define KUI_HAVE_PTY 0
#endif

static int g_pty_fd = -1;
#if KUI_HAVE_PTY
static pid_t g_pty_pid = -1;
#endif
static char g_pty_output[32768];
static int g_pty_length = 0;
static int g_pty_cols = 80;
static int g_pty_rows = 24;
static uint32_t g_pty_color = 0xFFFFFFFF;

#if KUI_HAVE_PTY
static void pty_append(const char *data, int length) {
    for (int i = 0; i < length; i++) {
        unsigned char c = (unsigned char)data[i];
        if (c == 0x1b) {
            int j = i + 1;
            if (j < length && data[j] == '[') {
                j++;
                int code = 0;
                while (j < length && data[j] >= '0' && data[j] <= '9') {
                    code = code * 10 + (data[j] - '0');
                    j++;
                }
                while (j < length && data[j] != 'm') j++;
                if (j < length && data[j] == 'm') {
                    if (code == 0) g_pty_color = 0xFFFFFFFF;
                    else if (code == 31) g_pty_color = 0xFF6B6BFF;
                    else if (code == 32) g_pty_color = 0x6BE08AFF;
                    else if (code == 33) g_pty_color = 0xFFD166FF;
                    else if (code == 34) g_pty_color = 0x7C9CFFFF;
                    i = j;
                    continue;
                }
            }
            continue;
        }
        if (g_pty_length < (int)sizeof(g_pty_output) - 1) {
            g_pty_output[g_pty_length++] = (char)c;
            g_pty_output[g_pty_length] = '\0';
        }
    }
}
#endif

static void pty_apply(KuiApp app, const char *out_key, const char *color_key,
                      const char *size_key) {
    if (app == 0) return;
    if (out_key != NULL) {
        KuiNode node = kui_node_find(app, out_key);
        if (node != 0) kui_node_text(app, node, g_pty_output);
    }
    if (color_key != NULL) {
        KuiNode node = kui_node_find(app, color_key);
        if (node != 0) kui_node_color(app, node, 41, g_pty_color);
    }
    if (size_key != NULL) {
        KuiNode node = kui_node_find(app, size_key);
        if (node != 0) {
            char size[64];
            snprintf(size, sizeof(size), "%dx%d", g_pty_cols, g_pty_rows);
            kui_node_text(app, node, size);
        }
    }
}

bool kui_pty_start(KuiApp app, const char *command, int cols, int rows) {
#if KUI_HAVE_PTY
    if (app == 0) return false;
    kui_pty_stop(app);
    g_pty_cols = cols > 0 ? cols : 80;
    g_pty_rows = rows > 0 ? rows : 24;
    g_pty_length = 0;
    g_pty_output[0] = '\0';
    g_pty_color = 0xFFFFFFFF;
    struct winsize size = {0};
    size.ws_col = (unsigned short)g_pty_cols;
    size.ws_row = (unsigned short)g_pty_rows;
    g_pty_pid = forkpty(&g_pty_fd, NULL, NULL, &size);
    if (g_pty_pid == 0) {
        execl("/bin/sh", "sh", "-lc", command != NULL ? command : "exec /bin/sh", (char *)NULL);
        _exit(127);
    }
    if (g_pty_pid < 0) {
        g_pty_fd = -1;
        return false;
    }
    int flags = fcntl(g_pty_fd, F_GETFL, 0);
    fcntl(g_pty_fd, F_SETFL, flags | O_NONBLOCK);
    return true;
#else
    (void)app; (void)command; (void)cols; (void)rows;
    return false;
#endif
}

int kui_pty_write(KuiApp app, const char *data) {
    (void)app;
#if KUI_HAVE_PTY
    if (g_pty_fd < 0 || data == NULL) return -1;
    ssize_t written = write(g_pty_fd, data, strlen(data));
    return written < 0 ? -1 : (int)written;
#else
    (void)data;
    return -1;
#endif
}

int kui_pty_resize(KuiApp app, int cols, int rows) {
    (void)app;
    if (cols <= 0 || rows <= 0) return -1;
    g_pty_cols = cols;
    g_pty_rows = rows;
#if KUI_HAVE_PTY
    if (g_pty_fd < 0) return 0;
    struct winsize size = {0};
    size.ws_col = (unsigned short)cols;
    size.ws_row = (unsigned short)rows;
    return ioctl(g_pty_fd, TIOCSWINSZ, &size) == 0 ? 0 : -1;
#else
    return 0;
#endif
}

int kui_pty_pump(KuiApp app, const char *out_key, const char *color_key,
                 const char *size_key) {
#if KUI_HAVE_PTY
    if (g_pty_fd >= 0) {
        char buffer[4096];
        for (int guard = 0; guard < 16; guard++) {
            ssize_t got = read(g_pty_fd, buffer, sizeof(buffer));
            if (got > 0) {
                pty_append(buffer, (int)got);
                continue;
            }
            break;
        }
    }
#endif
    pty_apply(app, out_key, color_key, size_key);
    return g_pty_length;
}

int kui_pty_output_length(void) {
    return g_pty_length;
}

int kui_pty_output_byte(int index) {
    if (index < 0 || index >= g_pty_length) return 0;
    return (unsigned char)g_pty_output[index];
}

int kui_pty_cols(void) { return g_pty_cols; }
int kui_pty_rows(void) { return g_pty_rows; }
uint32_t kui_pty_color(void) { return g_pty_color; }

void kui_pty_stop(KuiApp app) {
    (void)app;
#if KUI_HAVE_PTY
    if (g_pty_fd >= 0) close(g_pty_fd);
    if (g_pty_pid > 0) {
        kill(g_pty_pid, SIGHUP);
        waitpid(g_pty_pid, NULL, WNOHANG);
    }
#endif
    g_pty_fd = -1;
#if KUI_HAVE_PTY
    g_pty_pid = -1;
#endif
}
