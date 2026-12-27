#include "kui/kui.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__linux__) || (defined(__APPLE__) && !TARGET_OS_IPHONE)
#define KUI_HAVE_LSP 1
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#else
#define KUI_HAVE_LSP 0
#endif

static char g_lsp_output[65536];
static int g_lsp_length = 0;
static int g_lsp_id = 10;
static int g_lsp_in = -1;
static int g_lsp_out = -1;
#if KUI_HAVE_LSP
static pid_t g_lsp_pid = -1;
#endif

static void lsp_send(const char *json) {
#if KUI_HAVE_LSP
    if (g_lsp_in < 0 || json == NULL) return;
    char header[128];
    int n = snprintf(header, sizeof(header), "Content-Length: %zu\r\n\r\n", strlen(json));
    if (write(g_lsp_in, header, (size_t)n) < 0) return;
    if (write(g_lsp_in, json, strlen(json)) < 0) return;
#else
    (void)json;
#endif
}

static void lsp_append(const char *data, int length) {
    if (length <= 0) return;
    if (g_lsp_length + length >= (int)sizeof(g_lsp_output)) {
        int keep = (int)sizeof(g_lsp_output) / 2;
        memmove(g_lsp_output, g_lsp_output + g_lsp_length - keep, (size_t)keep);
        g_lsp_length = keep;
        g_lsp_output[g_lsp_length] = '\0';
    }
    int copy = length;
    if (g_lsp_length + copy >= (int)sizeof(g_lsp_output))
        copy = (int)sizeof(g_lsp_output) - g_lsp_length - 1;
    memcpy(g_lsp_output + g_lsp_length, data, (size_t)copy);
    g_lsp_length += copy;
    g_lsp_output[g_lsp_length] = '\0';
}

bool kui_lsp_start(KuiApp app) {
    (void)app;
#if KUI_HAVE_LSP
    if (g_lsp_in >= 0) return true;
    g_lsp_length = 0;
    g_lsp_output[0] = '\0';
    int in_pipe[2], out_pipe[2];
    if (pipe(in_pipe) != 0 || pipe(out_pipe) != 0) return false;
    g_lsp_pid = fork();
    if (g_lsp_pid == 0) {
        dup2(in_pipe[0], STDIN_FILENO);
        dup2(out_pipe[1], STDOUT_FILENO);
        close(in_pipe[0]); close(in_pipe[1]);
        close(out_pipe[0]); close(out_pipe[1]);
        execlp("clangd", "clangd", "--background-index=false", "--log=error", (char *)NULL);
        _exit(127);
    }
    if (g_lsp_pid < 0) return false;
    close(in_pipe[0]); close(out_pipe[1]);
    g_lsp_in = in_pipe[1];
    g_lsp_out = out_pipe[0];
    int flags = fcntl(g_lsp_out, F_GETFL, 0);
    fcntl(g_lsp_out, F_SETFL, flags | O_NONBLOCK);
    const char *source =
        "int main(void) {\n"
        "  int value = 1;\n"
        "  return value;\n"
        "}\n";
    FILE *file = fopen("/tmp/kui_lsp.c", "w");
    if (file != NULL) { fputs(source, file); fclose(file); }
    lsp_send("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{"
             "\"processId\":null,\"rootUri\":null,\"capabilities\":{}}}");
    lsp_send("{\"jsonrpc\":\"2.0\",\"method\":\"initialized\",\"params\":{}}");
    lsp_send("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{"
             "\"textDocument\":{\"uri\":\"file:///tmp/kui_lsp.c\",\"languageId\":\"c\","
             "\"version\":1,\"text\":\"int main(void) {\\n  int value = 1;\\n  return value;\\n}\\n\"}}}");
    return true;
#else
    return false;
#endif
}

int kui_lsp_command(KuiApp app, int kind) {
    (void)app;
#if KUI_HAVE_LSP
    if (g_lsp_in < 0) return -1;
    char request[512];
    g_lsp_id++;
    if (kind == 1) {
        snprintf(request, sizeof(request),
                 "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"textDocument/hover\",\"params\":{"
                 "\"textDocument\":{\"uri\":\"file:///tmp/kui_lsp.c\"},"
                 "\"position\":{\"line\":0,\"character\":4}}}", g_lsp_id);
    } else if (kind == 2) {
        snprintf(request, sizeof(request),
                 "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"textDocument/completion\",\"params\":{"
                 "\"textDocument\":{\"uri\":\"file:///tmp/kui_lsp.c\"},"
                 "\"position\":{\"line\":1,\"character\":6}}}", g_lsp_id);
    } else if (kind == 3) {
        snprintf(request, sizeof(request),
                 "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"textDocument/definition\",\"params\":{"
                 "\"textDocument\":{\"uri\":\"file:///tmp/kui_lsp.c\"},"
                 "\"position\":{\"line\":2,\"character\":10}}}", g_lsp_id);
    } else {
        return -1;
    }
    lsp_send(request);
    return g_lsp_id;
#else
    (void)kind;
    return -1;
#endif
}

int kui_lsp_pump(KuiApp app, const char *node_key) {
    (void)app; (void)node_key;
#if KUI_HAVE_LSP
    if (g_lsp_out >= 0) {
        char buffer[8192];
        for (int guard = 0; guard < 32; guard++) {
            ssize_t got = read(g_lsp_out, buffer, sizeof(buffer));
            if (got > 0) { lsp_append(buffer, (int)got); continue; }
            break;
        }
    }
#endif
    return g_lsp_length;
}

int kui_lsp_output_length(void) { return g_lsp_length; }

int kui_lsp_output_byte(int index) {
    if (index < 0 || index >= g_lsp_length) return 0;
    return (unsigned char)g_lsp_output[index];
}

void kui_lsp_stop(KuiApp app) {
    (void)app;
#if KUI_HAVE_LSP
    if (g_lsp_in >= 0) close(g_lsp_in);
    if (g_lsp_out >= 0) close(g_lsp_out);
    if (g_lsp_pid > 0) { kill(g_lsp_pid, SIGTERM); waitpid(g_lsp_pid, NULL, WNOHANG); }
#endif
    g_lsp_in = -1;
#if KUI_HAVE_LSP
    g_lsp_out = -1;
    g_lsp_pid = -1;
#endif
}
