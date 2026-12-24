#include "internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* AI agents use a running app through a socket that only its user can open. The app takes one line for
 * each request and answers with one line; kui/agents.kes gives the lines their meaning. The same file
 * holds the other end, for the copy of the program that an agent starts with --mcp. */

#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
/* A phone starts no programs for other programs, so nothing there could connect. */
bool kui_agent_listen(KuiApp app, const char *id) { (void)app; (void)id; return false; }
int kui_agent_next(void) { return -1; }
int kui_agent_byte(int index) { (void)index; return 0; }
void kui_agent_answer(const char *line) { (void)line; }
void kui_agent_close(void) {}
bool kui_agent_connect(const char *id) { (void)id; return false; }
int kui_agent_ask(const char *line) { (void)line; return -1; }
bool kui_agent_start(void) { return false; }
#else

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
typedef SOCKET Socket;
#define NO_SOCKET INVALID_SOCKET
#define SEND_FLAGS 0
/* afunix.h is missing from some toolchains. */
struct local_address { ADDRESS_FAMILY sun_family; char sun_path[108]; };
static void socket_close(Socket fd) { closesocket(fd); }
static void socket_end(Socket fd) { shutdown(fd, SD_BOTH); }
static bool sockets_ready(void) {
    static bool started;
    WSADATA data;
    if (!started) started = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    return started;
}
#else
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#if defined(SDL_PLATFORM_MACOS)
#include <mach-o/dyld.h>
#endif
typedef int Socket;
#define NO_SOCKET (-1)
#if defined(MSG_NOSIGNAL)
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif
#define local_address sockaddr_un
static void socket_close(Socket fd) { close(fd); }
static void socket_end(Socket fd) { shutdown(fd, SHUT_RDWR); }
static bool sockets_ready(void) { return true; }
#endif

#define CALLERS 16
#define LONGEST ((size_t)64 << 20) /* of a line; more is not a request */

typedef struct Request {
    struct Request *next;
    int caller;
    char *line;
} Request;

typedef struct {
    Socket fd;
    SDL_Thread *reader;
    int waiting; /* requests without an answer */
    bool used, ended, finished; /* ended: it sends no more; finished: its thread is done */
} Caller;

static struct {
    SDL_Mutex *lock;
    SDL_Thread *thread;
    Socket fd;
    KuiApp app;
    char path[108];
    Caller callers[CALLERS];
    Request *first, *last;
    int asking;    /* the caller of the last request that kui_agent_next returned, or -1 */
    bool closing;
} g_agent = {.fd = NO_SOCKET, .asking = -1};

static Socket g_line = NO_SOCKET; /* the other end, in the copy an agent started */
static char *g_text;              /* the last request or answer, for kui_agent_byte */
static size_t g_length;

static void keep(char *text) {
    free(g_text);
    g_text = text;
    g_length = text != NULL ? strlen(text) : 0;
}

int kui_agent_byte(int index) {
    return g_text != NULL && index >= 0 && (size_t)index < g_length ? (unsigned char)g_text[index] : 0;
}

/* A folder that is private to the person: nobody else can put a socket there or open this one. */
static bool address_of(const char *id, struct local_address *address) {
    char folder[1024] = "";
#if defined(_WIN32)
    /* The temporary folder of an account, below its AppData. */
    wchar_t wide[512];
    DWORD length = GetTempPathW(512, wide);
    if (length == 0 || length >= 512 ||
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, folder, sizeof(folder), NULL, NULL) == 0) return false;
#elif defined(SDL_PLATFORM_MACOS)
    size_t length = confstr(_CS_DARWIN_USER_TEMP_DIR, folder, sizeof(folder));
    if (length == 0 || length > sizeof(folder)) return false;
#else
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (runtime != NULL && runtime[0] == '/') snprintf(folder, sizeof(folder), "%s/", runtime);
    else {
        char *own = SDL_GetPrefPath("KestrelUI", "agents");
        if (own == NULL) return false;
        snprintf(folder, sizeof(folder), "%s", own);
        SDL_free(own);
        chmod(folder, 0700);
    }
#endif
    memset(address, 0, sizeof(*address));
    address->sun_family = AF_UNIX;
    int written = snprintf(address->sun_path, sizeof(address->sun_path), "%skui-agent-%016llx", folder,
                           (unsigned long long)kui_name_hash(id));
    return written > 0 && (size_t)written < sizeof(address->sun_path);
}

static Socket socket_open(void) {
    if (!sockets_ready()) return NO_SOCKET;
    Socket fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd == NO_SOCKET) return fd;
#if !defined(_WIN32)
    /* A program that the app starts must not hold the socket open. */
    fcntl(fd, F_SETFD, FD_CLOEXEC);
#if defined(SO_NOSIGPIPE)
    int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
#else
    SetHandleInformation((HANDLE)fd, HANDLE_FLAG_INHERIT, 0);
#endif
    return fd;
}

static Socket socket_to(const struct local_address *address) {
    Socket fd = socket_open();
    if (fd != NO_SOCKET && connect(fd, (const struct sockaddr *)address, sizeof(*address)) != 0) {
        socket_close(fd);
        fd = NO_SOCKET;
    }
    return fd;
}

static bool send_line(Socket fd, const char *line) {
    size_t length = strlen(line), done = 0;
    while (done <= length) {
        /* The end marker goes out as the line break. */
        const char *from = done < length ? line + done : "\n";
        size_t left = done < length ? length - done : 1;
        int part = left > (1 << 20) ? 1 << 20 : (int)left;
        int sent = (int)send(fd, from, part, SEND_FLAGS);
#if !defined(_WIN32)
        if (sent < 0 && errno == EINTR) continue;
#endif
        if (sent <= 0) return false;
        done += (size_t)sent;
    }
    return true;
}

/* An agent that stopped reading must not hold the app up for long. */
static void limit_wait(Socket fd) {
#if defined(_WIN32)
    DWORD patience = 5000;
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char *)&patience, sizeof(patience));
#else
    struct timeval patience = {.tv_sec = 5};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &patience, sizeof(patience));
#endif
}

typedef struct {
    char *data;
    size_t used, capacity, seen;
} Input;

/* The next line without its line break, or NULL at the end. The caller frees it. */
static char *receive_line(Socket fd, Input *input) {
    while (true) {
        char *end = input->used > input->seen ? memchr(input->data + input->seen, '\n', input->used - input->seen) : NULL;
        if (end != NULL) {
            size_t length = (size_t)(end - input->data);
            char *line = malloc(length + 1);
            if (line == NULL) return NULL;
            memcpy(line, input->data, length);
            line[length] = '\0';
            input->used -= length + 1;
            memmove(input->data, end + 1, input->used);
            input->seen = 0;
            return line;
        }
        input->seen = input->used;
        if (input->used == input->capacity) {
            size_t capacity = input->capacity > 0 ? input->capacity * 2 : 4096;
            char *grown = capacity <= LONGEST ? realloc(input->data, capacity) : NULL;
            if (grown == NULL) return NULL;
            input->data = grown;
            input->capacity = capacity;
        }
        size_t room = input->capacity - input->used;
        int got = (int)recv(fd, input->data + input->used, room > (1 << 20) ? 1 << 20 : (int)room, 0);
#if !defined(_WIN32)
        if (got < 0 && errno == EINTR) continue;
#endif
        if (got <= 0) return NULL;
        input->used += (size_t)got;
    }
}

/* Ends a connection once it has sent everything and has every answer. Called with the lock held. */
static void settle(Caller *caller) {
    if (caller->ended && caller->waiting == 0) socket_end(caller->fd);
}

static int read_main(void *data) {
    Caller *caller = data;
    Input input = {0};
    char *line;
    while ((line = receive_line(caller->fd, &input)) != NULL) {
        Request *request = calloc(1, sizeof(*request));
        if (request == NULL) {
            free(line);
            break;
        }
        request->caller = (int)(caller - g_agent.callers);
        request->line = line;
        SDL_LockMutex(g_agent.lock);
        if (g_agent.last != NULL) g_agent.last->next = request;
        else g_agent.first = request;
        g_agent.last = request;
        caller->waiting++;
        KuiApp app = g_agent.app;
        SDL_UnlockMutex(g_agent.lock);
        kui_app_post_agent(app);
    }
    free(input.data);
    SDL_LockMutex(g_agent.lock);
    caller->ended = true;
    settle(caller);
    caller->finished = true;
    SDL_UnlockMutex(g_agent.lock);
    return 0;
}

/* A free place, after clearing one whose caller is gone. Called with the lock held. */
static Caller *place(void) {
    for (int i = 0; i < CALLERS; i++) {
        Caller *caller = &g_agent.callers[i];
        if (caller->used && caller->finished && caller->waiting == 0) {
            SDL_WaitThread(caller->reader, NULL);
            socket_close(caller->fd);
            *caller = (Caller){0};
        }
        if (!caller->used) return caller;
    }
    return NULL;
}

static int accept_main(void *data) {
    (void)data;
    while (true) {
        Socket fd = accept(g_agent.fd, NULL, NULL);
        SDL_LockMutex(g_agent.lock);
        bool closing = g_agent.closing;
        if (closing || fd == NO_SOCKET) {
            SDL_UnlockMutex(g_agent.lock);
            if (fd != NO_SOCKET) socket_close(fd);
            if (closing) return 0;
            SDL_Delay(20); /* such as too many open files */
            continue;
        }
#if !defined(_WIN32)
        fcntl(fd, F_SETFD, FD_CLOEXEC);
#if defined(SO_NOSIGPIPE)
        int on = 1;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
#endif
        limit_wait(fd);
        Caller *caller = place();
        if (caller != NULL) {
            *caller = (Caller){.fd = fd, .used = true};
            caller->reader = SDL_CreateThread(read_main, "kui-agent", caller);
            if (caller->reader == NULL) {
                *caller = (Caller){0};
                caller = NULL;
            }
        }
        SDL_UnlockMutex(g_agent.lock);
        if (caller == NULL) socket_close(fd);
    }
}

bool kui_agent_listen(KuiApp app, const char *id) {
    struct local_address address;
    if (id == NULL || id[0] == '\0' || g_agent.fd != NO_SOCKET || !address_of(id, &address)) return false;
    /* The first copy of the app keeps its agents. */
    Socket other = socket_to(&address);
    if (other != NO_SOCKET) {
        socket_close(other);
        return false;
    }
    /* What a copy that crashed left behind. */
    SDL_RemovePath(address.sun_path);
    Socket fd = socket_open();
    if (fd == NO_SOCKET) return false;
    bool open = bind(fd, (const struct sockaddr *)&address, sizeof(address)) == 0;
#if !defined(_WIN32)
    open = open && chmod(address.sun_path, 0600) == 0;
#endif
    if (g_agent.lock == NULL) g_agent.lock = SDL_CreateMutex();
    if (!open || listen(fd, 16) != 0 || g_agent.lock == NULL) {
        socket_close(fd);
        return false;
    }
    g_agent.fd = fd;
    g_agent.app = app;
    g_agent.closing = false;
    snprintf(g_agent.path, sizeof(g_agent.path), "%s", address.sun_path);
    g_agent.thread = SDL_CreateThread(accept_main, "kui-agents", NULL);
    if (g_agent.thread == NULL) kui_agent_close();
    return g_agent.fd != NO_SOCKET;
}

int kui_agent_next(void) {
    if (g_agent.lock == NULL) return -1;
    SDL_LockMutex(g_agent.lock);
    Request *request = g_agent.first;
    if (request != NULL) {
        g_agent.first = request->next;
        if (g_agent.first == NULL) g_agent.last = NULL;
        g_agent.asking = request->caller;
    }
    SDL_UnlockMutex(g_agent.lock);
    if (request == NULL) return -1;
    keep(request->line);
    free(request);
    return (int)g_length;
}

void kui_agent_answer(const char *line) {
    if (g_agent.asking < 0 || line == NULL) return;
    Caller *caller = &g_agent.callers[g_agent.asking];
    g_agent.asking = -1;
    /* Its place stays taken while it waits, so the socket is still its own. A caller that is gone makes
     * the write fail, which is no concern of the app. */
    send_line(caller->fd, line);
    SDL_LockMutex(g_agent.lock);
    caller->waiting--;
    settle(caller);
    SDL_UnlockMutex(g_agent.lock);
}

void kui_agent_close(void) {
    if (g_agent.fd == NO_SOCKET) return;
    SDL_LockMutex(g_agent.lock);
    g_agent.closing = true;
    SDL_UnlockMutex(g_agent.lock);
    /* Closing a socket does not end an accept that waits on it everywhere, and a connection does. */
    struct local_address address = {.sun_family = AF_UNIX};
    memcpy(address.sun_path, g_agent.path, sizeof(address.sun_path));
    if (g_agent.thread != NULL) {
        Socket knock = socket_to(&address);
        if (knock == NO_SOCKET) socket_end(g_agent.fd);
        SDL_WaitThread(g_agent.thread, NULL);
        if (knock != NO_SOCKET) socket_close(knock);
    }
    socket_close(g_agent.fd);
    SDL_RemovePath(g_agent.path);
    for (int i = 0; i < CALLERS; i++) {
        Caller *caller = &g_agent.callers[i];
        if (!caller->used) continue;
        socket_end(caller->fd);
        SDL_WaitThread(caller->reader, NULL);
        socket_close(caller->fd);
        *caller = (Caller){0};
    }
    while (g_agent.first != NULL) {
        Request *next = g_agent.first->next;
        free(g_agent.first->line);
        free(g_agent.first);
        g_agent.first = next;
    }
    g_agent.last = NULL;
    g_agent.thread = NULL;
    g_agent.asking = -1;
    g_agent.fd = NO_SOCKET;
}

bool kui_agent_connect(const char *id) {
    struct local_address address;
    if (g_line != NO_SOCKET) socket_close(g_line);
    g_line = id != NULL && id[0] != '\0' && address_of(id, &address) ? socket_to(&address) : NO_SOCKET;
    return g_line != NO_SOCKET;
}

int kui_agent_ask(const char *line) {
    if (g_line == NO_SOCKET || line == NULL) return -1;
    Input input = {0};
    char *answer = send_line(g_line, line) ? receive_line(g_line, &input) : NULL;
    free(input.data);
    if (answer == NULL) {
        socket_close(g_line);
        g_line = NO_SOCKET;
        return -1;
    }
    keep(answer);
    return (int)g_length;
}

bool kui_agent_start(void) {
    char program[4096] = "";
#if defined(_WIN32)
    wchar_t wide[4096];
    DWORD length = GetModuleFileNameW(NULL, wide, 4096);
    if (length == 0 || length >= 4096 ||
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, program, sizeof(program), NULL, NULL) == 0) return false;
#elif defined(SDL_PLATFORM_MACOS)
    uint32_t size = sizeof(program);
    if (_NSGetExecutablePath(program, &size) != 0) return false;
    /* Through the Finder's way, an app has its own permissions rather than those of the agent, and it
     * opens behind the window in use. */
    char *inside = strstr(program, ".app/Contents/MacOS/");
    if (inside != NULL) {
        inside[4] = '\0';
        const char *words[] = {"/usr/bin/open", "-g", program, NULL};
        SDL_Process *opener = SDL_CreateProcess(words, false);
        int code = 1;
        bool opened = opener != NULL && SDL_WaitProcess(opener, true, &code) && code == 0;
        SDL_DestroyProcess(opener);
        return opened;
    }
#else
    ssize_t length = readlink("/proc/self/exe", program, sizeof(program) - 1);
    if (length <= 0) return false;
    program[length] = '\0';
#endif
    /* Its output must not mix with the lines the agent reads, and it goes on when the agent ends. */
    const char *words[] = {program, NULL};
    SDL_PropertiesID how = SDL_CreateProperties();
    SDL_SetPointerProperty(how, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)words);
    SDL_SetNumberProperty(how, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(how, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(how, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetBooleanProperty(how, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process *copy = SDL_CreateProcessWithProperties(how);
    SDL_DestroyProperties(how);
    SDL_DestroyProcess(copy);
    return copy != NULL;
}
#endif
