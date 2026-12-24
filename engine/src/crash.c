#include "internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Crash reports for kui.crashes. While the app runs, what it writes to standard error goes to a file
 * in its cache folder. A crash adds the reason and the stack and renames the file to crash.txt, which
 * the next launch offers to send. Nothing here uses the network. */

#if defined(__ANDROID__) || defined(SDL_PLATFORM_IOS)
/* The stores collect crash reports on phones. */
bool kui_crash_watch(const char *folder, const char *app) {
    (void)folder, (void)app;
    return false;
}
void kui_crash_done(void) {}
void kui_crash_trim(void) {}
#else

#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#else
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif
#if defined(__APPLE__) || defined(__GLIBC__)
#include <execinfo.h>
#define KUI_BACKTRACE 1
#endif
#endif

#define STACK_DEPTH 64
/* An app that logs without end must not fill the disk. */
#define LOG_LIMIT (1024 * 1024)

static struct {
    bool watching, registered;
    bool redirected; /* standard error goes to the file; it stays with a terminal */
    char *log, *report;
    int fd;    /* the file */
    int saved; /* the standard error the app was given, or -1 */
    off_t start; /* where the app's own messages begin */
} g_crash = {.fd = -1, .saved = -1};

/* How Kestrel's runtime and this file say that the app stopped on an error. */
static const char *const failures[] = {"runtime error: ", "\nerror: ", "\nkestrel: ", "\nThe app stopped on "};

static bool tells_of_failure(const char *text) {
    for (size_t i = 0; i < SDL_arraysize(failures); i++)
        if (strstr(text, failures[i]) != NULL) return true;
    return false;
}

#if defined(_WIN32)
static wchar_t *wide(const char *text) {
    return (wchar_t *)(void *)SDL_iconv_string("UTF-16LE", "UTF-8", text, strlen(text) + 1);
}

static int open_log(const char *path) {
    wchar_t *name = wide(path);
    int fd = name != NULL ? _wopen(name, _O_CREAT | _O_TRUNC | _O_RDWR | _O_APPEND | _O_BINARY, _S_IREAD | _S_IWRITE) : -1;
    SDL_free(name);
    return fd;
}

static bool move_file(const char *from, const char *to) {
    wchar_t *a = wide(from), *b = wide(to);
    bool moved = a != NULL && b != NULL && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING);
    SDL_free(a);
    SDL_free(b);
    return moved;
}

static bool owner_runs(int process) {
    HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)process);
    bool runs = handle != NULL && WaitForSingleObject(handle, 0) == WAIT_TIMEOUT;
    if (handle != NULL) CloseHandle(handle);
    return runs;
}

static int own_process(void) { return (int)GetCurrentProcessId(); }
/* _isatty also answers yes for NUL. */
static bool in_terminal(void) {
    DWORD mode;
    return GetConsoleMode((HANDLE)_get_osfhandle(2), &mode) != 0;
}
#define dup _dup
#define dup2 _dup2
#define close _close
#define lseek _lseek
#define read(fd, data, size) _read(fd, data, (unsigned)(size))
#define write(fd, data, size) _write(fd, data, (unsigned)(size))
#define ftruncate _chsize
#else
static int open_log(const char *path) {
    return open(path, O_CREAT | O_TRUNC | O_RDWR | O_APPEND | O_CLOEXEC, 0600);
}
static bool move_file(const char *from, const char *to) { return rename(from, to) == 0; }
static bool owner_runs(int process) { return kill(process, 0) == 0 || errno == EPERM; }
static int own_process(void) { return (int)getpid(); }
static bool in_terminal(void) { return isatty(2) != 0; }
#endif

static void put(const char *text) {
    size_t size = strlen(text);
    while (size > 0) {
        int wrote = (int)write(g_crash.fd, text, size);
        if (wrote <= 0) return;
        text += wrote;
        size -= (size_t)wrote;
    }
}

static void put_number(unsigned long long value, unsigned base) {
    char digits[32];
    int at = (int)sizeof(digits) - 1;
    digits[at] = '\0';
    do {
        digits[--at] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value > 0);
    put(digits + at);
}

/* Addresses count from the start of their file, so a build with symbols can name them. */
static void put_stack(void) {
    void *frames[STACK_DEPTH];
    put("\nStack:\n");
#if defined(KUI_BACKTRACE)
    backtrace_symbols_fd(frames, backtrace(frames, STACK_DEPTH), g_crash.fd);
#elif defined(_WIN32)
    int count = CaptureStackBackTrace(0, STACK_DEPTH, frames, NULL);
    for (int i = 0; i < count; i++) {
        HMODULE module = NULL;
        char name[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCSTR)frames[i], &module))
            GetModuleFileNameA(module, name, sizeof(name));
        const char *last = strrchr(name, '\\');
        put(last != NULL ? last + 1 : name);
        put(" 0x");
        put_number((unsigned long long)((uintptr_t)frames[i] - (uintptr_t)module), 16);
        put("\n");
    }
#else
    (void)frames;
    put("unavailable\n");
#endif
}

/* Gives the messages to whoever would have read them. Safe in a signal handler. */
static void pass_on(void) {
    if (!g_crash.redirected || g_crash.saved < 0) return;
    char part[1024];
    off_t end = lseek(g_crash.fd, 0, SEEK_END);
    lseek(g_crash.fd, g_crash.start < end ? g_crash.start : end, SEEK_SET);
    int size;
    while ((size = (int)read(g_crash.fd, part, sizeof(part))) > 0)
        if (write(g_crash.saved, part, size) < 0) break;
    dup2(g_crash.saved, 2);
}

/* Standard error as it was, and the file closed. Windows cannot rename an open one. */
static void stop_watching(void) {
    g_crash.watching = false;
    fflush(stderr);
    if (g_crash.redirected) {
        if (g_crash.saved >= 0) {
            dup2(g_crash.saved, 2);
            close(g_crash.saved);
        } else {
            /* A free descriptor 2 would go to the next file the app opens. */
#if defined(_WIN32)
            int nowhere = _open("NUL", _O_WRONLY);
#else
            int nowhere = open("/dev/null", O_WRONLY);
#endif
            dup2(nowhere, 2);
            if (nowhere > 2) close(nowhere);
        }
    }
    if (g_crash.fd >= 0) close(g_crash.fd);
    g_crash.fd = g_crash.saved = -1;
}

/* The app's messages, after a line break. Windows opens no second handle on a file being written. */
static char *messages(void) {
    off_t start = g_crash.start - 1, end = lseek(g_crash.fd, 0, SEEK_END);
    char *text = end >= start ? malloc((size_t)(end - start) + 1) : NULL;
    if (text == NULL) return NULL;
    lseek(g_crash.fd, start, SEEK_SET);
    size_t size = 0;
    int got;
    while (size < (size_t)(end - start) && (got = (int)read(g_crash.fd, text + size, (size_t)(end - start) - size)) > 0)
        size += (size_t)got;
    text[size] = '\0';
    return text;
}

/* A runtime error ends a Kestrel program with exit(1), and so does an Error that main returns. */
static void at_end(bool well) {
    if (!g_crash.watching) return;
    fflush(stderr);
    char *text = messages();
    bool failed = !well && text != NULL && tells_of_failure(text);
    free(text);
    pass_on();
    if (failed) put_stack();
    stop_watching();
    if (failed) move_file(g_crash.log, g_crash.report);
    else SDL_RemovePath(g_crash.log);
}

#if defined(__GLIBC__)
/* A graphics library may write a line that starts with "error: " and the app still works. Here the
 * system also says how the program ended. */
static void at_exit(int status, void *data) {
    (void)data;
    at_end(status == 0);
}
#else
static void at_exit(void) { at_end(false); }
#endif

#if defined(_WIN32)
static LONG WINAPI on_exception(EXCEPTION_POINTERS *exception) {
    if (g_crash.watching) {
        g_crash.watching = false;
        put("\nThe app stopped on Windows error 0x");
        put_number(exception->ExceptionRecord->ExceptionCode, 16);
        put("\n");
        put_stack();
        /* The next launch renames the file: this process still holds it open. */
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
static void watch_faults(void) { SetUnhandledExceptionFilter(on_exception); }
#else
static const int signals[] = {SIGSEGV, SIGBUS, SIGABRT, SIGILL, SIGFPE, SIGTRAP};
static struct sigaction before[SDL_arraysize(signals)];

static void on_signal(int number) {
    if (g_crash.watching) {
        g_crash.watching = false;
        pass_on();
        put("\nThe app stopped on signal ");
        put_number((unsigned long long)number, 10);
        put(number == SIGSEGV || number == SIGBUS ? " (bad memory access, or calls nested too deep)\n" : "\n");
        put_stack();
        rename(g_crash.log, g_crash.report);
    }
    /* Then what would have happened: Kestrel's own message, or the system's crash handling. */
    for (size_t i = 0; i < SDL_arraysize(signals); i++) {
        if (signals[i] != number) continue;
        sigaction(number, &before[i], NULL);
        if ((before[i].sa_flags & SA_SIGINFO) == 0 && before[i].sa_handler != SIG_DFL && before[i].sa_handler != SIG_IGN) {
            before[i].sa_handler(number);
            return;
        }
    }
    raise(number);
}

static void watch_faults(void) {
#if defined(KUI_BACKTRACE)
    /* The first call may load a library, which a signal handler must not do. */
    void *frame[1];
    backtrace(frame, 1);
#endif
    struct sigaction action = {0};
    action.sa_handler = on_signal;
    action.sa_flags = SA_ONSTACK; /* a stack overflow leaves no room on the usual one */
    sigemptyset(&action.sa_mask);
    for (size_t i = 0; i < SDL_arraysize(signals); i++) sigaction(signals[i], &action, &before[i]);
}
#endif

static void system_name(char *name, size_t size) {
#if defined(__APPLE__)
    char version[64] = "";
    size_t length = sizeof(version);
    sysctlbyname("kern.osproductversion", version, &length, NULL, 0);
    snprintf(name, size, "macOS %s", version);
#elif defined(_WIN32)
    /* GetVersionEx answers for the version in the app's manifest instead. */
    typedef LONG(WINAPI * GetVersionFunction)(OSVERSIONINFOW *);
    OSVERSIONINFOW version = {.dwOSVersionInfoSize = sizeof(version)};
    GetVersionFunction get = (GetVersionFunction)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    if (get != NULL) get(&version);
    snprintf(name, size, "Windows %lu.%lu.%lu", version.dwMajorVersion, version.dwMinorVersion, version.dwBuildNumber);
#else
    char line[256];
    snprintf(name, size, "Linux");
    FILE *file = fopen("/etc/os-release", "rb");
    while (file != NULL && fgets(line, sizeof(line), file) != NULL)
        if (sscanf(line, "PRETTY_NAME=\"%127[^\"]\"", line) == 1) snprintf(name, size, "%s", line);
    if (file != NULL) fclose(file);
#endif
}

static const char *processor(void) {
#if defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#else
    return "unknown processor";
#endif
}

/* A copy that could not finish its report, as after a stack overflow on Windows, left its messages. */
static void collect_leftovers(const char *folder) {
    int count = 0;
    char **names = SDL_GlobDirectory(folder, "messages-*.txt", 0, &count);
    for (int i = 0; names != NULL && i < count; i++) {
        int process = 0;
        if (sscanf(names[i], "messages-%d.txt", &process) != 1 || process <= 0 || owner_runs(process)) continue;
        char *path = NULL;
        if (SDL_asprintf(&path, "%s%s", folder, names[i]) < 0) continue;
        char *text = SDL_LoadFile(path, NULL);
        if (text == NULL || !tells_of_failure(text) || !move_file(path, g_crash.report)) SDL_RemovePath(path);
        SDL_free(text);
        SDL_free(path);
    }
    SDL_free(names);
}

bool kui_crash_watch(const char *folder, const char *app) {
    if (g_crash.watching || folder == NULL || folder[0] == '\0') return false;
    SDL_free(g_crash.log);
    SDL_free(g_crash.report);
    g_crash.log = g_crash.report = NULL;
    if (SDL_asprintf(&g_crash.report, "%scrash.txt", folder) < 0 ||
        SDL_asprintf(&g_crash.log, "%smessages-%d.txt", folder, own_process()) < 0) return false;
    collect_leftovers(folder);
    g_crash.fd = open_log(g_crash.log);
    if (g_crash.fd < 0) return false;

    char system[160], when[64] = "";
    system_name(system, sizeof(system));
    time_t now = time(NULL);
    struct tm *utc = gmtime(&now);
    if (utc != NULL) strftime(when, sizeof(when), "%Y-%m-%d %H:%M UTC", utc);
    put("App: ");
    put(app != NULL ? app : "");
    put("\nSystem: ");
    put(system);
    put(", ");
    put(processor());
    put("\nStarted: ");
    put(when);
    put("\n\n");
    g_crash.start = lseek(g_crash.fd, 0, SEEK_CUR);

    fflush(stderr);
#if defined(_WIN32)
    /* A windowed program starts without a standard error; this gives the C library one. */
    if (_fileno(stderr) < 0) {
        g_crash.redirected = freopen("NUL", "w", stderr) != NULL && _dup2(g_crash.fd, _fileno(stderr)) == 0;
    } else
#endif
    if (!in_terminal()) {
        g_crash.saved = dup(2);
        g_crash.redirected = dup2(g_crash.fd, 2) >= 0;
    }
#if defined(_WIN32)
    /* Kestrel's own handler for a stack overflow writes to the system's handle. */
    if (g_crash.redirected) SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(_fileno(stderr)));
#endif
    if (!g_crash.redirected) put("The app ran in a terminal, which shows its messages.\n");
    g_crash.watching = true;
    if (!g_crash.registered) {
        g_crash.registered = true;
#if defined(__GLIBC__)
        on_exit(at_exit, NULL);
#else
        atexit(at_exit);
#endif
        watch_faults();
    }
    return true;
}

void kui_crash_done(void) {
    if (!g_crash.watching) return;
    fflush(stderr);
    pass_on();
    stop_watching();
    SDL_RemovePath(g_crash.log);
}

void kui_crash_trim(void) {
    struct stat state;
    if (!g_crash.watching || fstat(g_crash.fd, &state) != 0 || state.st_size < LOG_LIMIT) return;
    /* Keeps the heading. New messages append after it. */
    if (ftruncate(g_crash.fd, g_crash.start) == 0) put("Earlier messages were dropped.\n");
}
#endif
