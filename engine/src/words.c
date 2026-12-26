/* The words that the engine itself shows: buttons of system dialogs, the tray's own lines and the menus that
 * SDL gives a Mac app. The framework hands over a table when the app's language changes. A word that the table
 * lacks stays in English. */
#include "internal.h"

#include <string.h>

/* "English\tSaid\n" for each word. Only the thread that draws reads and writes it. */
static char *g_words;

static const char *find(const char *english, size_t *length) {
    size_t wanted = strlen(english);
    for (const char *line = g_words; line != NULL && *line != '\0';) {
        size_t all = strcspn(line, "\n");
        if (all > wanted && line[wanted] == '\t' && strncmp(line, english, wanted) == 0) {
            *length = all - wanted - 1;
            return line + wanted + 1;
        }
        line += all + (line[all] == '\n');
    }
    *length = wanted;
    return english;
}

/* Adds bytes to `out` and returns whether all of them fit. A cut never leaves half a letter. */
static bool add(char *out, size_t capacity, size_t *used, const char *text, size_t length) {
    bool fits = length < capacity - *used;
    if (!fits) {
        length = capacity - *used - 1;
        while (length > 0 && ((unsigned char)text[length] & 0xC0) == 0x80) length--;
    }
    memcpy(out + *used, text, length);
    *used += length;
    out[*used] = '\0';
    return fits;
}

void kui_say(char *out, size_t capacity, const char *english, const char *app) {
    size_t length = 0, used = 0;
    const char *said = find(english, &length), *end = said + length;
    if (capacity == 0) return;
    out[0] = '\0';
    while (said < end) {
        const char *hole = app != NULL ? strstr(said, "{app}") : NULL;
        if (hole == NULL || hole >= end) { add(out, capacity, &used, said, (size_t)(end - said)); return; }
        if (!add(out, capacity, &used, said, (size_t)(hole - said)) || !add(out, capacity, &used, app, strlen(app))) return;
        said = hole + 5;
    }
}

void kui_app_words(KuiApp handle, const char *words) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return;
    char *said = words != NULL && words[0] != '\0' ? SDL_strdup(words) : NULL;
    SDL_free(g_words);
    g_words = said;
    kui_native_menu_platform_words();
#ifdef __ANDROID__
    kui_android_words();
#endif
    /* One more round of the loop, so that objects which keep their own words read the new ones. */
    kui_app_post_step(handle, 0, 0);
}
