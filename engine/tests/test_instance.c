#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
void kui_instance_expect_taps(KuiApp app);
#endif

/* Links and files to open: words of the command line, what the system pushes, and what a second copy
 * hands over. The test starts itself as that second copy. */

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

static bool next_is(const char *expected) {
    char text[1024];
    int length = kui_opened_next();
    if (expected == NULL) return length < 0;
    if (length < 0 || length >= (int)sizeof(text)) return false;
    for (int i = 0; i < length; i++) text[i] = (char)kui_opened_byte(i);
    text[length] = '\0';
    if (strcmp(text, expected) == 0) return true;
    fprintf(stderr, "opened %s instead of %s\n", text, expected);
    return false;
}

static bool open_event(KuiApp app) {
    for (int i = 0; i < 600; i++) {
        if (kui_event_poll(app, 50.0) && kui_event_kind(app) == KUI_EVENT_OPEN) return true;
        SDL_Delay(5);
    }
    return false;
}

#if defined(_WIN32) || defined(__linux__)
static void second_copy(KuiApp app, const char *program, const char *id, const char *what) {
    const char *words[] = {program, id, what, NULL};
    SDL_Process *copy = SDL_CreateProcess(words, false);
    CHECK(copy != NULL);
    CHECK(open_event(app));
    int code = -1;
    CHECK(SDL_WaitProcess(copy, true, &code));
    CHECK(code == 0);
    SDL_DestroyProcess(copy);
}
#endif

int main(int argc, char **argv) {
    if (argc > 1) {
        /* A second copy: it must hand its word over and end. */
        kui_open_argument(argc > 2 ? argv[2] : "");
        bool tapped = argc > 2 && strncmp(argv[2], "kui-", 4) == 0;
        return kui_instance_claim(argv[1], "Test", !tapped) ? 1 : 0;
    }
    char id[64];
    snprintf(id, sizeof(id), "org.example.instance.%llu", (unsigned long long)SDL_GetPerformanceCounter());
    kui_open_argument("counter://first");
    CHECK(kui_instance_claim(id, "Test", true));
    KuiApp app = kui_app_create("instance", 100, 100, KUI_APP_HEADLESS);
    CHECK(app != 0);
    kui_instance_listen(app);
    CHECK(open_event(app));
    CHECK(next_is("counter://first"));
    CHECK(next_is(NULL));

    /* macOS and phones deliver through SDL while the app runs. */
    kui_open_push(app, "counter://pushed");
    kui_open_push(app, "counter://again?a=1&b=%20");
    CHECK(open_event(app));
    CHECK(next_is("counter://pushed"));
    CHECK(next_is("counter://again?a=1&b=%20"));
    CHECK(next_is(NULL));

    /* A path means the same wherever this app or the running copy moves its working folder. */
    const char *name = "kui instance test.txt";
    FILE *file = fopen(name, "wb");
    CHECK(file != NULL);
    fclose(file);
    kui_open_argument(name);
    int length = kui_opened_next();
    CHECK(length > (int)strlen(name));
    char path[4096];
    CHECK(length < (int)sizeof(path));
    for (int i = 0; i < length; i++) path[i] = (char)kui_opened_byte(i);
    path[length] = '\0';
#if !defined(_WIN32)
    CHECK(path[0] == '/');
    char url[5000];
    snprintf(url, sizeof(url), "file://%s", path);
    char *space = strstr(url, "kui instance");
    CHECK(space != NULL);
    snprintf(space, sizeof(url) - (size_t)(space - url), "kui%%20instance%%20test.txt");
    kui_open_argument(url);
    CHECK(next_is(path));
#endif
    remove(name);

#if defined(_WIN32) || defined(__linux__)
    while (kui_event_poll(app, 0.0)) {}
    second_copy(app, argv[0], id, "counter://second");
    CHECK(next_is("counter://second"));
    second_copy(app, argv[0], id, "");
    CHECK(next_is(NULL));
    /* Once released, a new launch runs by itself. */
    kui_instance_release();
#if defined(_WIN32)
    /* A tap on a notification reaches the copy that sent it, though the app allows several copies. */
    kui_instance_claim(id, "Test", false);
    kui_instance_expect_taps(app);
    second_copy(app, argv[0], id, "kui-0123456789abcdef:note%3A1%262");
    CHECK(next_is("note:1&2"));
    kui_instance_release();
#endif
    const char *words[] = {argv[0], id, "", NULL};
    SDL_Process *copy = SDL_CreateProcess(words, false);
    int code = -1;
    CHECK(copy != NULL && SDL_WaitProcess(copy, true, &code) && code == 1);
    SDL_DestroyProcess(copy);
#else
    kui_instance_release();
#endif
    kui_app_destroy(app);
    puts("instance passed");
    return 0;
}
