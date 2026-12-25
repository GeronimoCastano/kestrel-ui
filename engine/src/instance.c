#include "internal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* What the system asks an app to open: links and files from its launch, from another launch of the
 * same app, or from macOS and iOS while it runs. A running copy takes over a second launch, as macOS
 * does by itself for apps in the Finder and the Dock. */

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define KUI_INSTANCE_WINDOWS 1
#elif defined(__linux__) && !defined(__ANDROID__)
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#define KUI_INSTANCE_LINUX 1
#endif

static struct {
    SDL_SpinLock lock;
    char **waiting; /* not read yet, oldest first */
    int count, capacity;
    char *current; /* the last one kui_opened_next returned */
    KuiApp app;    /* receives what another launch sends */
    char id[256], title[256];
    bool tapped; /* a tap on a notification started this copy */
} g_open;

const char *kui_instance_id(void) { return g_open.id; }
const char *kui_instance_title(void) { return g_open.title; }

static void add(char *what) {
    if (what == NULL) return;
    SDL_LockSpinlock(&g_open.lock);
    if (g_open.count == g_open.capacity) {
        int capacity = g_open.capacity > 0 ? g_open.capacity * 2 : 4;
        char **grown = realloc(g_open.waiting, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) {
            SDL_UnlockSpinlock(&g_open.lock);
            SDL_free(what);
            return;
        }
        g_open.waiting = grown;
        g_open.capacity = capacity;
    }
    g_open.waiting[g_open.count++] = what;
    SDL_UnlockSpinlock(&g_open.lock);
}

void kui_open_push(KuiApp app, const char *what) {
    if (what != NULL && what[0] != '\0') add(SDL_strdup(what));
    kui_app_post_open(app != 0 ? app : g_open.app);
}

int kui_opened_next(void) {
    SDL_free(g_open.current);
    g_open.current = NULL;
    SDL_LockSpinlock(&g_open.lock);
    if (g_open.count > 0) {
        g_open.current = g_open.waiting[0];
        g_open.count--;
        memmove(g_open.waiting, g_open.waiting + 1, (size_t)g_open.count * sizeof(*g_open.waiting));
    }
    SDL_UnlockSpinlock(&g_open.lock);
    return g_open.current != NULL ? (int)strlen(g_open.current) : -1;
}

int kui_opened_byte(int index) {
    if (g_open.current == NULL || index < 0 || (size_t)index >= strlen(g_open.current)) return 0;
    return (unsigned char)g_open.current[index];
}

static char *without_escapes(const char *path) {
    char *decoded = malloc(strlen(path) + 1), *out = decoded;
    if (decoded == NULL) return NULL;
    while (*path != '\0') {
        unsigned byte;
        if (path[0] == '%' && isxdigit((unsigned char)path[1]) && isxdigit((unsigned char)path[2]) &&
            sscanf(path + 1, "%2x", &byte) == 1 && byte != 0) {
            *out++ = (char)byte;
            path += 3;
        } else {
            *out++ = *path++;
        }
    }
    *out = '\0';
    return decoded;
}

#if defined(KUI_INSTANCE_WINDOWS)
/* Windows starts an app from a notification with "kui-0123456789abcdef:" and the escaped link. */
static const char *tapped_link(const char *argument) {
    if (strncmp(argument, "kui-", 4) != 0) return NULL;
    for (int i = 4; i < 20; i++)
        if (!isxdigit((unsigned char)argument[i])) return NULL;
    return argument[20] == ':' ? argument + 21 : NULL;
}
#else
/* Linux desktops pass a file as file:///home/me/a%20b.md. */
static char *file_of_url(const char *url) {
    if (strncmp(url, "file://", 7) != 0) return NULL;
    const char *path = strchr(url + 7, '/'); /* past a host name */
    return path != NULL ? without_escapes(path) : NULL;
}
#endif

/* A relative path means nothing to a copy that already runs, and this one changes its working folder
 * when its window opens. */
void kui_open_argument(const char *argument) {
    if (argument == NULL || argument[0] == '\0') return;
#if defined(KUI_INSTANCE_WINDOWS)
    const char *link = tapped_link(argument);
    if (link != NULL) {
        g_open.tapped = true;
        char *decoded = without_escapes(link);
        if (decoded != NULL && decoded[0] != '\0') add(SDL_strdup(decoded));
        free(decoded);
        return;
    }
    wchar_t *wide = (wchar_t *)(void *)SDL_iconv_string("UTF-16LE", "UTF-8", argument, strlen(argument) + 1);
    if (wide != NULL && GetFileAttributesW(wide) != INVALID_FILE_ATTRIBUTES) {
        DWORD length = GetFullPathNameW(wide, 0, NULL, NULL);
        wchar_t *full = length > 0 ? SDL_calloc(length, sizeof(*full)) : NULL;
        if (full != NULL && GetFullPathNameW(wide, length, full, NULL) > 0)
            add(SDL_iconv_string("UTF-8", "UTF-16LE", (const char *)full, (wcslen(full) + 1) * sizeof(*full)));
        else add(SDL_strdup(argument));
        SDL_free(full);
        SDL_free(wide);
        return;
    }
    SDL_free(wide);
#else
    char *decoded = file_of_url(argument);
    char *full = realpath(decoded != NULL ? decoded : argument, NULL);
    free(decoded);
    if (full != NULL) {
        add(SDL_strdup(full));
        free(full);
        return;
    }
#endif
    add(SDL_strdup(argument));
}

static void named(const char *id, const char *title) {
    SDL_strlcpy(g_open.id, id != NULL ? id : "", sizeof(g_open.id));
    SDL_strlcpy(g_open.title, title != NULL ? title : "", sizeof(g_open.title));
#if defined(KUI_INSTANCE_WINDOWS)
    /* A build that was never packaged goes by the name of its program. */
    if (g_open.id[0] == '\0') {
        wchar_t path[MAX_PATH];
        DWORD length = GetModuleFileNameW(NULL, path, MAX_PATH);
        while (length > 0 && path[length - 1] != L'\\') length--;
        WideCharToMultiByte(CP_UTF8, 0, path + length, -1, g_open.id, (int)sizeof(g_open.id) - 1, NULL, NULL);
    }
#endif
}

/* App ids hold characters that a socket or mutex name cannot, and socket names are short. */
uint64_t kui_name_hash(const char *id) {
    uint64_t hash = 14695981039346656037ull;
    for (const char *c = id; *c != '\0'; c++) hash = (hash ^ (unsigned char)*c) * 1099511628211ull;
    return hash;
}

#if defined(KUI_INSTANCE_WINDOWS) || defined(KUI_INSTANCE_LINUX)
/* Each text with its end marker, one after another. */
static char *pack(size_t *size) {
    *size = 0;
    for (int i = 0; i < g_open.count; i++) *size += strlen(g_open.waiting[i]) + 1;
    char *packed = malloc(*size + 1), *at = packed;
    for (int i = 0; packed != NULL && i < g_open.count; i++) {
        size_t length = strlen(g_open.waiting[i]) + 1;
        memcpy(at, g_open.waiting[i], length);
        at += length;
    }
    return packed;
}

static void unpack(const char *data, size_t size) {
    for (size_t at = 0; at < size;) {
        size_t length = SDL_strnlen(data + at, size - at);
        if (at + length == size) break; /* cut short */
        if (length > 0) add(SDL_strdup(data + at));
        at += length + 1;
    }
    /* A launch without a file or link sends nothing and still brings the window forward. */
    kui_app_post_open(g_open.app);
}
#endif

#if defined(KUI_INSTANCE_WINDOWS)
static HANDLE g_mutex;
static HWND g_window;
static wchar_t g_name[64]; /* of the mutex, the window and its class */
static SDL_Thread *g_listener;
static SDL_Semaphore *g_listening;

static LRESULT CALLBACK received(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_COPYDATA) {
        const COPYDATASTRUCT *data = (const COPYDATASTRUCT *)l;
        unpack(data->lpData != NULL ? data->lpData : "", data->lpData != NULL ? data->cbData : 0);
        return TRUE;
    }
    if (message == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(window, message, w, l);
}

/* The window has a thread of its own, so an app that is busy still takes what another launch sends. */
static int listen_main(void *data) {
    (void)data;
    WNDCLASSW class = {.lpfnWndProc = received, .hInstance = GetModuleHandleW(NULL), .lpszClassName = g_name};
    RegisterClassW(&class);
    g_window = CreateWindowExW(0, g_name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, class.hInstance, NULL);
    bool open = g_window != NULL;
    SDL_SignalSemaphore(g_listening);
    MSG message;
    while (open && GetMessageW(&message, NULL, 0, 0) > 0) DispatchMessageW(&message);
    return 0;
}

/* False when another copy runs already. */
static bool hold(void) {
    if (g_open.id[0] == '\0' || g_mutex != NULL) return true;
    swprintf(g_name, 64, L"kui-%016llx", (unsigned long long)kui_name_hash(g_open.id));
    /* Unnamed prefixes are per session, so another signed-in user has a copy of their own. */
    g_mutex = CreateMutexW(NULL, FALSE, g_name);
    if (g_mutex == NULL) return true;
    if (GetLastError() != ERROR_ALREADY_EXISTS) {
        g_listening = SDL_CreateSemaphore(0);
        if (g_listening != NULL) g_listener = SDL_CreateThread(listen_main, "kui-instance", NULL);
        if (g_listener != NULL) SDL_WaitSemaphore(g_listening);
        return true;
    }
    CloseHandle(g_mutex);
    g_mutex = NULL;
    return false;
}

void kui_instance_expect_taps(KuiApp app) {
    if (hold()) g_open.app = app;
}

bool kui_instance_claim(const char *id, const char *title, bool single) {
    named(id, title);
    if ((!single && !g_open.tapped) || hold()) return true;
    HWND window = NULL;
    /* The other copy may have started a moment ago. */
    for (int tries = 0; tries < 50 && window == NULL; tries++) {
        window = FindWindowExW(HWND_MESSAGE, NULL, g_name, NULL);
        if (window == NULL) Sleep(100);
    }
    if (window == NULL) return true;
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    AllowSetForegroundWindow(process);
    size_t size;
    char *packed = pack(&size);
    COPYDATASTRUCT data = {.cbData = (DWORD)size, .lpData = packed};
    DWORD_PTR answer = 0;
    bool sent = packed != NULL && SendMessageTimeoutW(window, WM_COPYDATA, 0, (LPARAM)&data, SMTO_ABORTIFHUNG, 5000, &answer) != 0;
    free(packed);
    return !sent;
}

void kui_instance_listen(KuiApp app) {
    g_open.app = app;
    if (g_open.count > 0) kui_app_post_open(app);
}

void kui_instance_release(void) {
    g_open.app = 0;
    /* Only the thread that made a window can destroy it, which WM_CLOSE does. */
    if (g_window != NULL) PostMessageW(g_window, WM_CLOSE, 0, 0);
    if (g_listener != NULL) SDL_WaitThread(g_listener, NULL);
    /* SDL on Windows has no way to destroy one before the first is made, not even NULL. */
    if (g_listening != NULL) SDL_DestroySemaphore(g_listening);
    if (g_mutex != NULL) CloseHandle(g_mutex);
    g_window = NULL;
    g_listener = NULL;
    g_listening = NULL;
    g_mutex = NULL;
}
#elif defined(KUI_INSTANCE_LINUX)
static int g_lock = -1, g_socket = -1;
static SDL_Thread *g_listener;

/* The user's runtime folder is private to them, so nobody else can send or receive. */
static bool address_of(const char *id, char *lock, size_t lock_size, struct sockaddr_un *address) {
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    char *own = runtime == NULL || runtime[0] != '/' ? SDL_GetPrefPath("KestrelUI", id) : NULL;
    const char *folder = own != NULL ? own : runtime;
    unsigned long long hash = kui_name_hash(id);
    address->sun_family = AF_UNIX;
    bool fits = folder != NULL && folder[0] == '/' &&
        snprintf(lock, lock_size, "%s/kui-%016llx.lock", folder, hash) < (int)lock_size &&
        snprintf(address->sun_path, sizeof(address->sun_path), "%s/kui-%016llx", folder, hash) < (int)sizeof(address->sun_path);
    SDL_free(own);
    return fits;
}

static bool hand_over(const struct sockaddr_un *address) {
    size_t size;
    char *packed = pack(&size);
    bool sent = false;
    /* The other copy may have started a moment ago. */
    for (int tries = 0; packed != NULL && tries < 50 && !sent; tries++) {
        int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) break;
        if (connect(fd, (const struct sockaddr *)address, sizeof(*address)) == 0) {
            size_t done = 0;
            while (done < size) {
                ssize_t wrote = send(fd, packed + done, size - done, MSG_NOSIGNAL);
                if (wrote <= 0) break;
                done += (size_t)wrote;
            }
            sent = done == size;
        }
        close(fd);
        if (!sent) SDL_Delay(100);
    }
    free(packed);
    return sent;
}

bool kui_instance_claim(const char *id, const char *title, bool single) {
    char lock[PATH_MAX];
    struct sockaddr_un address;
    named(id, title);
    if (!single || g_open.id[0] == '\0' || g_lock >= 0 || !address_of(id, lock, sizeof(lock), &address)) return true;
    g_lock = open(lock, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (g_lock < 0) return true;
    /* The system drops the lock when its owner ends, however it ends. */
    if (flock(g_lock, LOCK_EX | LOCK_NB) != 0) {
        close(g_lock);
        g_lock = -1;
        return !hand_over(&address);
    }
    unlink(address.sun_path);
    g_socket = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (g_socket >= 0 && (bind(g_socket, (struct sockaddr *)&address, sizeof(address)) != 0 || listen(g_socket, 16) != 0)) {
        close(g_socket);
        g_socket = -1;
    }
    return true;
}

static int listen_main(void *data) {
    (void)data;
    while (true) {
        int fd = accept(g_socket, NULL, NULL);
        if (fd < 0 && (errno == EINTR || errno == ECONNABORTED)) continue;
        if (fd < 0) return 0; /* kui_instance_release shut the socket down */
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        struct timeval patience = {.tv_sec = 2};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof(patience));
        char *text = NULL;
        size_t size = 0, capacity = 0;
        while (true) {
            if (size == capacity) {
                capacity = capacity > 0 ? capacity * 2 : 1024;
                char *grown = realloc(text, capacity);
                if (grown == NULL) break;
                text = grown;
            }
            ssize_t got = read(fd, text + size, capacity - size);
            if (got <= 0) break;
            size += (size_t)got;
        }
        close(fd);
        unpack(text, size);
        free(text);
    }
}

void kui_instance_listen(KuiApp app) {
    g_open.app = app;
    if (g_open.count > 0) kui_app_post_open(app);
    if (g_socket >= 0 && g_listener == NULL) g_listener = SDL_CreateThread(listen_main, "kui-instance", NULL);
}

void kui_instance_release(void) {
    g_open.app = 0;
    if (g_socket >= 0) shutdown(g_socket, SHUT_RDWR);
    if (g_listener != NULL) SDL_WaitThread(g_listener, NULL);
    if (g_socket >= 0) close(g_socket);
    if (g_lock >= 0) close(g_lock);
    g_listener = NULL;
    g_socket = g_lock = -1;
}
#else
/* macOS opens the running copy by itself, and phones run one copy. */
bool kui_instance_claim(const char *id, const char *title, bool single) {
    (void)single;
    named(id, title);
    return true;
}

void kui_instance_listen(KuiApp app) {
    g_open.app = app;
    if (g_open.count > 0) kui_app_post_open(app);
}

void kui_instance_release(void) { g_open.app = 0; }
#endif
