/* Runs this same program as an app's helper and reads what it reports: its arguments, and whether it
 * is still running after the app stops it. No shell or system program is needed, so the test means the
 * same on every platform. */
#include <SDL3/SDL.h>
#include <kui/kui.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;

static void check(bool ok, const char *what) {
    if (ok) return;
    fprintf(stderr, "FAIL: %s\n", what);
    failures++;
}

/* The helper: writes its arguments, then a dot every 20 ms until something stops it. */
static int helper(int argc, char **argv) {
    FILE *file = fopen(argv[2], "wb");
    if (file == NULL) return 1;
    for (int i = 3; i < argc; i++) fprintf(file, "<%s>", argv[i]);
    fputc('\n', file);
    for (int i = 0; i < 500; i++) {
        fputc('.', file);
        fflush(file);
        SDL_Delay(20);
    }
    fclose(file);
    return 0;
}

static size_t contents(const char *path, char *out, size_t capacity) {
    FILE *file = fopen(path, "rb");
    size_t length = file != NULL ? fread(out, 1, capacity - 1, file) : 0;
    if (file != NULL) fclose(file);
    out[length] = 0;
    return length;
}

int main(int argc, char **argv) {
    if (argc > 2 && strcmp(argv[1], "helper") == 0) return helper(argc, argv);
    char path[256];
    SDL_snprintf(path, sizeof(path), "kui-child-test.%d.txt", (int)(SDL_GetTicksNS() % 1000000));
    remove(path);

    KuiApp app = kui_app_create_agent("child");
    check(kui_child_run(app) == 0, "an empty list starts nothing");
    kui_child_word(app, "kui-no-such-program");
    check(kui_child_run(app) == 0, "a missing program is not reported as started");

    const char *words[] = {argv[0], "helper", path, "it's; echo no", "", "a \"b\" c", "ends\\", "sp ace\\", "$HOME %PATH%"};
    for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++) kui_child_word(app, words[i]);
    int pid = kui_child_run(app);
    check(pid > 0, "the helper starts");
    kui_child_word(app, "ignored");
    check(kui_child_run(app) == pid, "a second start returns the running helper");

    static char text[65536];
    for (int i = 0; i < 250 && strchr(text, '.') == NULL; i++) {
        SDL_Delay(20);
        contents(path, text, sizeof(text));
    }
    const char *expected = "<it's; echo no><><a \"b\" c><ends\\><sp ace\\><$HOME %PATH%>\n.";
    check(strncmp(text, expected, strlen(expected)) == 0, "every argument arrives unchanged");
    if (failures > 0) fprintf(stderr, "read: %.200s\n", text);

    kui_child_stop(app);
    size_t stopped = contents(path, text, sizeof(text));
    SDL_Delay(200);
    check(contents(path, text, sizeof(text)) == stopped, "a stopped helper writes nothing more");

    /* A folder of somebody else's can have any name, and git must get it whole. */
    const char *folder = "kui-git-test'; mkdir kui-git-ran; echo '";
    check(SDL_CreateDirectory(folder), "the folder is made");
    check(kui_git_run(app, folder, "--version", NULL) == 0, "git runs in a folder with quotes in its name");
    check(!SDL_GetPathInfo("kui-git-ran", NULL), "the name of a folder runs nothing");
    SDL_RemovePath(folder);
    SDL_RemovePath("kui-git-ran");
    kui_app_destroy(app);
    remove(path);
    if (failures == 0) printf("child ok\n");
    return failures == 0 ? 0 : 1;
}
