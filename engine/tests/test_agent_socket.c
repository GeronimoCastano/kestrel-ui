#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* An agent's requests reach the app one by one, and each answer goes back to the one that asked. The
 * test starts itself as the copies that agents run. */

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

static char *text_of(int length) {
    char *text = malloc((size_t)length + 1);
    CHECK(text != NULL);
    for (int i = 0; i < length; i++) text[i] = (char)kui_agent_byte(i);
    text[length] = '\0';
    return text;
}

/* A copy that sends `count` requests of `size` bytes and expects each one back. */
static int copy_main(const char *id, const char *name, int count, int size) {
    CHECK(kui_agent_connect(id));
    char *line = malloc((size_t)size + 64);
    CHECK(line != NULL);
    for (int i = 0; i < count; i++) {
        int start = snprintf(line, 64, "%s %d é ", name, i);
        for (int j = start; j < start + size; j++) line[j] = (char)('a' + (j * 7 + i) % 26);
        line[start + size] = '\0';
        int length = kui_agent_ask(line);
        CHECK(length == start + size);
        char *back = text_of(length);
        CHECK(strcmp(back, line) == 0);
        free(back);
    }
    free(line);
    return 0;
}

static SDL_Process *copy_of(const char *program, const char *id, const char *name, const char *count, const char *size) {
    const char *words[] = {program, id, name, count, size, NULL};
    SDL_Process *copy = SDL_CreateProcess(words, false);
    CHECK(copy != NULL);
    return copy;
}

/* Answers every request with itself until the copies have ended. */
static int serve(KuiApp app, SDL_Process **copies, int count) {
    int served = 0, running = count;
    for (int turns = 0; running > 0 && turns < 4000; turns++) {
        if (kui_event_poll(app, 20.0)) {
            int length;
            while ((length = kui_agent_next()) >= 0) {
                char *line = text_of(length);
                kui_agent_answer(line);
                free(line);
                served++;
            }
        }
        for (int i = 0; i < count; i++) {
            int code = -1;
            if (copies[i] == NULL || !SDL_WaitProcess(copies[i], false, &code)) continue;
            CHECK(code == 0);
            SDL_DestroyProcess(copies[i]);
            copies[i] = NULL;
            running--;
        }
    }
    CHECK(running == 0);
    return served;
}

int main(int argc, char **argv) {
    if (argc == 5) return copy_main(argv[1], argv[2], atoi(argv[3]), atoi(argv[4]));
    char id[64];
    snprintf(id, sizeof(id), "org.example.agents.%llu", (unsigned long long)SDL_GetPerformanceCounter());
    /* The app does not run yet. */
    CHECK(!kui_agent_connect(id));
    CHECK(kui_agent_ask("{}") == -1);
    CHECK(kui_agent_next() == -1);

    KuiApp app = kui_app_create("agents", 100, 100, KUI_APP_HEADLESS);
    CHECK(app != 0);
    CHECK(kui_agent_listen(app, id));
    CHECK(!kui_agent_listen(app, id));

    SDL_Process *copies[24] = {copy_of(argv[0], id, "one", "200", "10")};
    CHECK(serve(app, copies, 1) == 200);

    /* Several at once, and more than there is room for at once, one after another. */
    for (int round = 0; round < 3; round++) {
        for (int i = 0; i < 8; i++) {
            char name[16];
            snprintf(name, sizeof(name), "copy%d", i);
            copies[i] = copy_of(argv[0], id, name, "50", "3000");
        }
        CHECK(serve(app, copies, 8) == 400);
    }

    /* As long as a picture of a large window. */
    copies[0] = copy_of(argv[0], id, "long", "3", "6000000");
    CHECK(serve(app, copies, 1) == 3);

    /* An app that ends tells the copy that waits, and leaves nothing behind. */
    CHECK(kui_agent_connect(id));
    kui_agent_close();
    CHECK(kui_agent_ask("{}") == -1);
    CHECK(!kui_agent_connect(id));
    CHECK(kui_agent_listen(app, id));
    CHECK(kui_agent_connect(id));
    kui_agent_close();
    kui_app_destroy(app);
    puts("agent socket: ok");
    return 0;
}
