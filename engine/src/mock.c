#include "internal.h"
#include <stdio.h>
#include <string.h>

const char *kui_version(void) { return KUI_VERSION; }

int kui_mock_stream(const char *prompt, char *out, int capacity) {
    if (out == NULL || capacity <= 0) {
        return -1;
    }
    const char *prefix = prompt != NULL && strstr(prompt, "shell") != NULL
                             ? "I will inspect the tree first.\n\n"
                             : "Here is the change.\n\n";
    const char *body = "1. Read the failing test.\n2. Patch the renderer.\n3. Run the suite.\n";
    int written = snprintf(out, (size_t)capacity, "%s%s", prefix, body);
    return written >= capacity ? -1 : written;
}

int kui_mock_token_count(const char *text) {
    if (text == NULL) {
        return 0;
    }
    int count = 0;
    bool in_word = false;
    for (const char *p = text; *p != '\0'; p++) {
        bool space = *p == ' ' || *p == '\n' || *p == '\t';
        if (!space && !in_word) {
            count++;
        }
        in_word = !space;
    }
    return count;
}
