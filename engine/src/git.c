#include "kui/kui.h"
#include "internal.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#if defined(_WIN32)
#define kui_popen _popen
#define kui_pclose _pclose
#else
#define kui_popen popen
#define kui_pclose pclose
#endif

static char g_git_output[16384];

/* The folder as one word of the shell, whatever its name holds. False when that is impossible. */
static bool quote(const char *dir, char *out, size_t size) {
    size_t used = 0;
#if defined(_WIN32)
    const char mark = '"';
    if (strchr(dir, '"') != NULL) return false; /* no Windows name holds one */
#else
    const char mark = '\'';
#endif
    out[used++] = mark;
    for (; *dir != '\0'; dir++) {
        if (used + 6 > size) return false;
        if (*dir == '\'') {
#if !defined(_WIN32)
            memcpy(out + used, "'\\'", 3); /* ends the quotes and adds the mark by itself */
            used += 3;
#endif
        }
        out[used++] = *dir;
    }
    out[used++] = mark;
    out[used] = '\0';
    return true;
}

int kui_git_run(KuiApp app, const char *dir, const char *command, const char *node_key) {
    if (command == NULL) return -1;
    if (dir == NULL || dir[0] == '\0') {
        const char *env = getenv("KUI_GIT_DIR");
        dir = (env != NULL && env[0] != '\0') ? env : ".";
    }
    char folder[4096], line[8192];
    int length = quote(dir, folder, sizeof(folder)) ? snprintf(line, sizeof(line), "git -C %s %s 2>&1", folder, command) : -1;
    FILE *pipe = length > 0 && (size_t)length < sizeof(line) ? kui_popen(line, "r") : NULL;
    if (pipe == NULL) {
        snprintf(g_git_output, sizeof(g_git_output), "git is unavailable");
        return -1;
    }
    size_t used = 0;
    while (used + 1 < sizeof(g_git_output) &&
           fgets(g_git_output + used, (int)(sizeof(g_git_output) - used), pipe) != NULL) {
        used = strlen(g_git_output);
    }
    int status = kui_pclose(pipe);
    if (node_key != NULL && node_key[0] != '\0') {
        KuiNode node = kui_node_find(app, node_key);
        if (node != 0) kui_node_text(app, node, g_git_output);
    }
#if defined(_WIN32)
    return status;
#else
    return status == 0 ? 0 : -1;
#endif
}
