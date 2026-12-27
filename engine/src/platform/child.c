/* The helper program an app may run for as long as it lives. Stopping the helper also stops what it
 * started: a process group does that on POSIX systems, and a job object does it on Windows. */
#include "../internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

static void forget_words(KuiAppRec *app) {
    for (int i = 0; i < app->child_word_count; i++) free(app->child_words[i]);
    free(app->child_words);
    app->child_words = NULL;
    app->child_word_count = 0;
}

void kui_child_word(KuiApp app_handle, const char *word) {
    KuiAppRec *app = kui_internal_app(app_handle);
    if (app == NULL || word == NULL) return;
    char *copy = malloc(strlen(word) + 1);
    /* Room for this word and the NULL that ends the list. */
    char **grown = realloc(app->child_words, (size_t)(app->child_word_count + 2) * sizeof(char *));
    if (grown != NULL) app->child_words = grown;
    if (copy == NULL || grown == NULL) {
        free(copy);
        return;
    }
    strcpy(copy, word);
    app->child_words[app->child_word_count++] = copy;
    app->child_words[app->child_word_count] = NULL;
}

#ifdef _WIN32

typedef struct Line {
    wchar_t *text;
    size_t length;
    size_t capacity;
    bool failed;
} Line;

static void put(Line *line, wchar_t c) {
    if (line->length + 1 >= line->capacity) {
        size_t capacity = line->capacity ? line->capacity * 2 : 256;
        wchar_t *grown = realloc(line->text, capacity * sizeof(wchar_t));
        if (grown == NULL) {
            line->failed = true;
            return;
        }
        line->text = grown;
        line->capacity = capacity;
    }
    line->text[line->length++] = c;
    line->text[line->length] = 0;
}

static wchar_t *wide(const char *text) {
    int count = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    wchar_t *out = count > 0 ? malloc((size_t)count * sizeof(wchar_t)) : NULL;
    if (out != NULL) MultiByteToWideChar(CP_UTF8, 0, text, -1, out, count);
    return out;
}

/* Adds one argument the way programs split a command line: backslashes are doubled only in front of a
 * quote. */
static void put_argument(Line *line, const char *argument) {
    wchar_t *text = wide(argument);
    if (text == NULL) {
        line->failed = true;
        return;
    }
    if (line->length > 0) put(line, L' ');
    put(line, L'"');
    for (size_t i = 0;; i++) {
        size_t slashes = 0;
        for (; text[i] == L'\\'; i++) slashes++;
        if (text[i] == 0 || text[i] == L'"') slashes *= 2;
        if (text[i] == L'"') slashes++;
        while (slashes-- > 0) put(line, L'\\');
        if (text[i] == 0) break;
        put(line, text[i]);
    }
    put(line, L'"');
    free(text);
}

/* cmd.exe reads a batch file's arguments by its own rules, which no quoting makes safe. */
static bool is_batch(const wchar_t *path) {
    size_t length = wcslen(path);
    while (length > 0 && (path[length - 1] == L' ' || path[length - 1] == L'.')) length--;
    return length >= 4 && (_wcsnicmp(path + length - 4, L".bat", 4) == 0 || _wcsnicmp(path + length - 4, L".cmd", 4) == 0);
}

static int start(KuiAppRec *app, const wchar_t *program, wchar_t *line) {
    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (job == NULL) return 0;
    /* Closing the job stops every program in it, also when this app ends without cleaning up. */
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
    memset(&limits, 0, sizeof(limits));
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    STARTUPINFOW setup;
    memset(&setup, 0, sizeof(setup));
    setup.cb = sizeof(setup);
    PROCESS_INFORMATION child;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
        !CreateProcessW(program, line, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &setup, &child)) {
        CloseHandle(job);
        return 0;
    }
    /* The program joins the job before its first instruction, so nothing it starts can escape. */
    if (!AssignProcessToJobObject(job, child.hProcess)) {
        TerminateProcess(child.hProcess, 1);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
        CloseHandle(job);
        return 0;
    }
    ResumeThread(child.hThread);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    app->child_job = job;
    app->child_pid = (int)child.dwProcessId;
    return app->child_pid;
}

int kui_child_run(KuiApp app_handle) {
    KuiAppRec *app = kui_internal_app(app_handle);
    if (app == NULL) return 0;
    if (app->child_pid > 0 || app->child_word_count == 0) {
        forget_words(app);
        return app->child_pid;
    }
    static wchar_t found[32768];
    wchar_t *name = wide(app->child_words[0]);
    DWORD size = name != NULL ? SearchPathW(NULL, name, L".exe", 32768, found, NULL) : 0;
    free(name);
    int pid = 0;
    if (size > 0 && size < 32768 && !is_batch(found)) {
        Line line = {0};
        for (int i = 0; i < app->child_word_count; i++) put_argument(&line, app->child_words[i]);
        if (!line.failed) pid = start(app, found, line.text);
        free(line.text);
    }
    forget_words(app);
    return pid;
}

int kui_child_start(KuiApp app_handle, const char *command) {
    KuiAppRec *app = kui_internal_app(app_handle);
    if (app == NULL || command == NULL || command[0] == '\0') return 0;
    if (app->child_pid > 0) return app->child_pid;
    wchar_t shell[MAX_PATH + 16];
    UINT size = GetSystemDirectoryW(shell, MAX_PATH);
    if (size == 0 || size > MAX_PATH) return 0;
    wcscat(shell, L"\\cmd.exe");
    /* /s keeps the command between the outer quotes exactly as it is. */
    wchar_t *text = wide(command);
    if (text == NULL) return 0;
    Line line = {0};
    for (const wchar_t *at = L"cmd.exe /d /s /c \""; *at != 0; at++) put(&line, *at);
    for (const wchar_t *at = text; *at != 0; at++) put(&line, *at);
    put(&line, L'"');
    int pid = line.failed ? 0 : start(app, shell, line.text);
    free(line.text);
    free(text);
    return pid;
}

void kui_child_stop(KuiApp app_handle) {
    KuiAppRec *app = kui_internal_app(app_handle);
    if (app == NULL) return;
    forget_words(app);
    if (app->child_pid <= 0) return;
    TerminateJobObject(app->child_job, 1);
    CloseHandle(app->child_job);
    app->child_job = NULL;
    app->child_pid = 0;
}

#else

/* Starts `words` and returns the process id, or 0 when the program could not start. The pipe closes when
 * the new program begins, so a byte on it means that it never did. */
static int start(KuiAppRec *app, char **words) {
#if defined(__APPLE__) && TARGET_OS_IPHONE
    /* iOS lets no app start another program, and an app in its store must not ask for it. */
    (void)app;
    (void)words;
    return 0;
#else
    int report[2];
    if (pipe(report) != 0) return 0;
    fcntl(report[0], F_SETFD, FD_CLOEXEC);
    fcntl(report[1], F_SETFD, FD_CLOEXEC);
    pid_t pid = fork();
    if (pid == 0) {
        /* Its own group, so stopping the helper also stops what it started. */
        setsid();
        execvp(words[0], words);
        char failed = 1;
        ssize_t sent = write(report[1], &failed, 1);
        _exit(sent == 1 ? 127 : 126);
    }
    close(report[1]);
    char failed = 0;
    ssize_t got = 0;
    if (pid > 0) {
        do got = read(report[0], &failed, 1);
        while (got < 0 && errno == EINTR);
    }
    close(report[0]);
    if (pid < 0) return 0;
    if (got > 0) {
        waitpid(pid, NULL, 0);
        return 0;
    }
    app->child_pid = (int)pid;
    return app->child_pid;
#endif
}

int kui_child_run(KuiApp app_handle) {
    KuiAppRec *app = kui_internal_app(app_handle);
    if (app == NULL) return 0;
    int pid = app->child_pid;
    if (pid <= 0) pid = app->child_word_count > 0 ? start(app, app->child_words) : 0;
    forget_words(app);
    return pid;
}

int kui_child_start(KuiApp app_handle, const char *command) {
    KuiAppRec *app = kui_internal_app(app_handle);
    if (app == NULL || command == NULL || command[0] == '\0') return 0;
    if (app->child_pid > 0) return app->child_pid;
    char *words[] = {"/bin/sh", "-c", (char *)command, NULL};
    return start(app, words);
}

void kui_child_stop(KuiApp app_handle) {
    KuiAppRec *app = kui_internal_app(app_handle);
    if (app == NULL) return;
    forget_words(app);
    if (app->child_pid <= 0) return;
    pid_t pid = (pid_t)app->child_pid;
    kill(-pid, SIGTERM);
    kill(pid, SIGTERM);
    for (int i = 0; i < 25; i++) {
        if (waitpid(pid, NULL, WNOHANG) == pid) {
            app->child_pid = 0;
            return;
        }
        usleep(20000);
    }
    kill(-pid, SIGKILL);
    waitpid(pid, NULL, 0);
    app->child_pid = 0;
}

#endif
