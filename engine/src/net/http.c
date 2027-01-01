/* HTTP requests and a one-shot loopback listener.
 *
 * A request runs in the background and finishes as a worker event: the app passes a message
 * number, and when the response is complete the engine posts that message with the request id
 * as the event data (kui_event_http reads it). The app then reads the status and the body
 * byte by byte and frees the request. A request with a save path writes its body to that file
 * instead, which is how images are cached.
 *
 * Apple platforms send through NSURLSession (http_apple.m), so the system's proxy settings,
 * certificate store and HTTP/2 apply. Windows sends through WinHTTP (http_win32.c) for the same
 * reason. Android sends through the system's client in Java (KestrelRequest.java). Linux uses
 * libcurl when the build found it (KUI_HAVE_CURL); without it a request fails at once with
 * status 0.
 *
 * The loopback listener accepts one browser redirect on 127.0.0.1, which is how a desktop app
 * receives an OAuth authorization code (RFC 8252). */
#include "net/http.h"
#include "../internal.h"
#include "net/java.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#endif

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET kui_socket;
#define KUI_BAD_SOCKET INVALID_SOCKET
#define kui_close_socket closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int kui_socket;
#define KUI_BAD_SOCKET (-1)
#define kui_close_socket close
#endif

static SDL_Mutex *g_lock;
static KuiHttpRequest **g_requests;
static int g_request_count;
static int g_request_cap;
static int g_next_id = 1;
/* Whether the test answers the requests itself. */
static bool g_serves;

static void ensure_lock(void) {
    /* The first request comes from the app's thread, before any backend thread exists. */
    if (g_lock == NULL) g_lock = SDL_CreateMutex();
}

static char *copy(const char *text) {
    if (text == NULL) return NULL;
    size_t length = strlen(text);
    char *out = malloc(length + 1);
    if (out != NULL) memcpy(out, text, length + 1);
    return out;
}

static void request_free(KuiHttpRequest *request) {
    if (request == NULL) return;
    free(request->method);
    free(request->url);
    free(request->headers);
    free(request->body);
    free(request->save_path);
    free(request->data);
    free(request->response_headers);
    free(request);
}

/* Callers hold g_lock. */
static int find_index(int id) {
    for (int i = 0; i < g_request_count; i++) {
        if (g_requests[i]->id == id) return i;
    }
    return -1;
}

static KuiHttpRequest *find_request(KuiApp app, int id) {
    int index = find_index(id);
    if (index < 0 || g_requests[index]->app != app) return NULL;
    return g_requests[index];
}

/* Callers hold g_lock. */
static bool too_large(KuiHttpRequest *request) {
    if (request->picture && request->received > KUI_PICTURE_LARGEST) request->stopped = true;
    return request->stopped;
}

bool kui_http_progress(KuiHttpRequest *request, size_t bytes) {
    SDL_LockMutex(g_lock);
    request->received += (double)bytes;
    bool wanted = !too_large(request);
    SDL_UnlockMutex(g_lock);
    return wanted;
}

#if defined(__APPLE__)
/* NSURLSession counts by itself, so a look now and then has to find a picture that goes on too long. */
static bool g_watched;

static Uint32 SDLCALL watch_pictures(void *data, SDL_TimerID timer, Uint32 interval) {
    (void)data, (void)timer;
    bool running = false;
    SDL_LockMutex(g_lock);
    for (int i = 0; i < g_request_count; i++) {
        KuiHttpRequest *request = g_requests[i];
        if (!request->picture || request->status >= 0 || request->task == NULL) continue;
        running = true;
        if (request->stopped) continue;
        request->received = kui_http_backend_received(request);
        if (too_large(request)) kui_http_backend_stop(request);
    }
    g_watched = running;
    SDL_UnlockMutex(g_lock);
    return running ? interval : 0;
}
#endif

void kui_http_finish(KuiHttpRequest *request, int status, const unsigned char *data, size_t length,
                     const char *headers, size_t headers_length) {
    SDL_LockMutex(g_lock);
#if defined(__APPLE__)
    if (request->task != NULL) {
        request->received = kui_http_backend_received(request);
        kui_http_backend_done(request);
        request->task = NULL;
    }
#endif
    if (!request->abandoned) {
        if (data != NULL && length > 0) {
            request->data = malloc(length);
            if (request->data != NULL) {
                memcpy(request->data, data, length);
                request->length = length;
            }
        }
        if (headers != NULL && headers_length > 0) {
            request->response_headers = malloc(headers_length + 1);
            if (request->response_headers != NULL) {
                memcpy(request->response_headers, headers, headers_length);
                request->response_headers[headers_length] = '\0';
            }
        }
        request->status = request->stopped ? 413 : status;
        if (!request->picture) kui_app_post(request->app, request->msg, (void *)(intptr_t)request->id);
        kui_wake(request->app);
        SDL_UnlockMutex(g_lock);
        return;
    }
    /* The app went away while the request ran: nobody will read or free it. */
    int index = find_index(request->id);
    if (index >= 0) g_requests[index] = g_requests[--g_request_count];
    SDL_UnlockMutex(g_lock);
    request_free(request);
}

static int start_request(KuiApp app, const char *method, const char *url, const char *headers,
                         const char *body, const char *save_path, const char *certificate, int msg, bool picture) {
    if (app == 0 || url == NULL || url[0] == '\0') return 0;
    ensure_lock();
    KuiHttpRequest *request = calloc(1, sizeof(*request));
    if (request == NULL) return 0;
    request->app = app;
    request->msg = msg;
    request->picture = picture;
    request->status = -1;
    request->method = copy(method != NULL && method[0] != '\0' ? method : "GET");
    request->url = copy(url);
    request->headers = copy(headers != NULL ? headers : "");
    /* The lines may end with \r\n. The backends split them at \n, and Apple's drops a value with a \r. */
    if (request->headers != NULL) {
        char *kept = request->headers;
        for (const char *c = kept; *c != '\0'; c++) {
            if (*c != '\r') *kept++ = *c;
        }
        *kept = '\0';
    }
    request->body = body != NULL && body[0] != '\0' ? copy(body) : NULL;
    request->save_path = save_path != NULL && save_path[0] != '\0' ? copy(save_path) : NULL;
    request->pin = kui_pin_read(certificate, url);
    SDL_LockMutex(g_lock);
    if (g_request_count == g_request_cap) {
        int cap = g_request_cap == 0 ? 32 : g_request_cap * 2;
        KuiHttpRequest **grown = realloc(g_requests, (size_t)cap * sizeof(*grown));
        if (grown == NULL) {
            SDL_UnlockMutex(g_lock);
            request_free(request);
            return 0;
        }
        g_requests = grown;
        g_request_cap = cap;
    }
    request->id = g_next_id++;
    g_requests[g_request_count++] = request;
    int id = request->id;
    SDL_UnlockMutex(g_lock);
    if (getenv("KUI_HEADLESS") != NULL && getenv("KUI_HTTP_LIVE") == NULL) {
        /* Headless runs are tests: they never reach the network. */
        request->held = g_serves;
        if (!request->held) kui_http_finish(request, 0, NULL, 0, NULL, 0);
    } else if (request->pin.kind == KUI_PIN_BAD) {
        kui_http_finish(request, 0, NULL, 0, NULL, 0);
    } else {
        kui_http_backend_start(request);
    }
    return id;
}

int kui_http_request(KuiApp app, const char *method, const char *url, const char *headers,
                     const char *body, const char *save_path, const char *certificate, int msg) {
    return start_request(app, method, url, headers, body, save_path, certificate, msg, false);
}

/* Some servers refuse a visitor without a name, and some pick the format by what a visitor reads. */
#if defined(_WIN32)
#define PICTURE_HEADERS "User-Agent: Kestrel-UI\nAccept: image/png,image/jpeg,image/gif"
#else
#define PICTURE_HEADERS "User-Agent: Kestrel-UI\nAccept: image/webp,image/png,image/jpeg,image/gif"
#endif

int kui_http_picture(KuiApp app, const char *url, const char *headers, const char *certificate, const char *save_path) {
    char *lines = NULL;
    if (headers == NULL) headers = "";
    if (SDL_asprintf(&lines, "%s%s%s", PICTURE_HEADERS, headers[0] != '\0' ? "\n" : "", headers) < 0) return 0;
    int id = start_request(app, "GET", url, lines, NULL, save_path, certificate, 0, true);
    SDL_free(lines);
#if defined(__APPLE__)
    SDL_LockMutex(g_lock);
    bool watch = id != 0 && !g_watched;
    if (watch) g_watched = true;
    SDL_UnlockMutex(g_lock);
    if (watch && SDL_AddTimer(100, watch_pictures, NULL) == 0) g_watched = false;
#endif
    return id;
}

void kui_test_serve(bool on) { g_serves = on; }

int kui_test_picture(void) {
    int id = 0;
    if (g_lock == NULL) return 0;
    SDL_LockMutex(g_lock);
    for (int i = 0; i < g_request_count; i++) {
        KuiHttpRequest *request = g_requests[i];
        if (request->picture && request->held && !request->listed && request->status < 0 && (id == 0 || request->id < id)) id = request->id;
    }
    if (id != 0) g_requests[find_index(id)]->listed = true;
    SDL_UnlockMutex(g_lock);
    return id;
}

KuiApp kui_test_picture_window(int id) {
    SDL_LockMutex(g_lock);
    int index = find_index(id);
    KuiApp app = index >= 0 ? g_requests[index]->app : 0;
    SDL_UnlockMutex(g_lock);
    return app;
}

int kui_test_picture_byte(int id, int index) {
    SDL_LockMutex(g_lock);
    int at = find_index(id);
    int byte = -1;
    if (at >= 0 && index >= 0) {
        /* The address, a line break and the headers. */
        const char *url = g_requests[at]->url, *headers = g_requests[at]->headers;
        size_t length = strlen(url), place = (size_t)index;
        if (place < length) byte = (unsigned char)url[place];
        else if (place == length) byte = '\n';
        else if (place - length - 1 < strlen(headers)) byte = (unsigned char)headers[place - length - 1];
    }
    SDL_UnlockMutex(g_lock);
    return byte;
}

bool kui_test_answer(KuiApp app, int id, int status, const char *headers, const char *body) {
    if (g_lock == NULL) return false;
    SDL_LockMutex(g_lock);
    int index = find_index(id);
    KuiHttpRequest *request = index >= 0 && g_requests[index]->app == app && g_requests[index]->held &&
        g_requests[index]->status < 0
        ? g_requests[index] : NULL;
    SDL_UnlockMutex(g_lock);
    if (request == NULL) return false;
    size_t length = body != NULL ? strlen(body) : 0;
    /* A picture does not fit in text, so the answer names a file that holds it. */
    if (request->picture) {
        size_t size = 0;
        void *data = length > 0 && status >= 200 && status < 300 ? SDL_LoadFile(kui_image_file(body), &size) : NULL;
        if (data != NULL) SDL_SaveFile(request->save_path, data, size);
        SDL_free(data);
        kui_http_finish(request, status, NULL, 0, headers, headers != NULL ? strlen(headers) : 0);
        return true;
    }
    /* As from a real server, a request with a save path leaves its body in the file. */
    if (request->save_path != NULL && status > 0) {
        FILE *file = fopen(request->save_path, "wb");
        if (file == NULL || fwrite(body != NULL ? body : "", 1, length, file) != length) status = 0;
        if (file != NULL && fclose(file) != 0) status = 0;
        length = 0;
    }
    kui_http_finish(request, status, (const unsigned char *)body, length, headers,
                    headers != NULL ? strlen(headers) : 0);
    return true;
}

int kui_event_http(KuiApp app) {
    if (!kui_event_is(app, KUI_EVENT_WORKER)) return 0;
    return (int)(intptr_t)kui_event_data(app);
}

int kui_http_status(KuiApp app, int id) {
    if (g_lock == NULL) return 0;
    SDL_LockMutex(g_lock);
    KuiHttpRequest *request = find_request(app, id);
    int status = request != NULL ? request->status : 0;
    SDL_UnlockMutex(g_lock);
    return status;
}

int kui_http_failure(KuiApp app, int id) {
    if (g_lock == NULL) return KUI_FAILURE_NONE;
    SDL_LockMutex(g_lock);
    KuiHttpRequest *request = find_request(app, id);
    int failure = request != NULL && request->status == 0 ? (request->failure != 0 ? request->failure : KUI_FAILURE_OTHER) : KUI_FAILURE_NONE;
    SDL_UnlockMutex(g_lock);
    return failure;
}

double kui_http_received(KuiApp app, int id) {
    if (g_lock == NULL) return 0.0;
    SDL_LockMutex(g_lock);
    KuiHttpRequest *request = find_request(app, id);
    double received = request != NULL ? request->received : 0.0;
#if defined(__APPLE__)
    if (request != NULL && request->task != NULL) received = kui_http_backend_received(request);
#endif
    SDL_UnlockMutex(g_lock);
    return received;
}

/* What a response header said, without its name, leading space or trailing whitespace. */
static const char *header_value(const KuiHttpRequest *request, const char *name, size_t *length) {
    if (request == NULL || request->status < 0 || request->response_headers == NULL || name == NULL) return NULL;
    if (name[0] == '\0') {
        if (length != NULL) *length = strlen(request->response_headers);
        return request->response_headers;
    }
    size_t name_length = strlen(name);
    const char *line = request->response_headers;
    while (line != NULL && *line != '\0') {
        const char *end = strchr(line, '\n');
        size_t line_length = end != NULL ? (size_t)(end - line) : strlen(line);
        if (line_length > name_length && line[name_length] == ':' &&
            SDL_strncasecmp(line, name, name_length) == 0) {
            const char *value = line + name_length + 1;
            const char *limit = line + line_length;
            while (value < limit && (*value == ' ' || *value == '\t')) value++;
            while (limit > value && (limit[-1] == ' ' || limit[-1] == '\t' || limit[-1] == '\r')) limit--;
            if (length != NULL) *length = (size_t)(limit - value);
            return value;
        }
        line = end != NULL ? end + 1 : NULL;
    }
    return NULL;
}

int kui_http_header_length(KuiApp app, int id, const char *name) {
    if (g_lock == NULL) return 0;
    SDL_LockMutex(g_lock);
    size_t length = 0;
    const char *value = header_value(find_request(app, id), name, &length);
    SDL_UnlockMutex(g_lock);
    return value != NULL ? (int)length : 0;
}

int kui_http_header_byte(KuiApp app, int id, const char *name, int index) {
    if (g_lock == NULL) return -1;
    SDL_LockMutex(g_lock);
    size_t length = 0;
    const char *value = header_value(find_request(app, id), name, &length);
    int byte = value != NULL && index >= 0 && (size_t)index < length ? (unsigned char)value[index] : -1;
    SDL_UnlockMutex(g_lock);
    return byte;
}

int kui_http_length(KuiApp app, int id) {
    if (g_lock == NULL) return 0;
    SDL_LockMutex(g_lock);
    KuiHttpRequest *request = find_request(app, id);
    int length = request != NULL && request->status >= 0 ? (int)request->length : 0;
    SDL_UnlockMutex(g_lock);
    return length;
}

int kui_http_byte(KuiApp app, int id, int index) {
    if (g_lock == NULL) return -1;
    SDL_LockMutex(g_lock);
    KuiHttpRequest *request = find_request(app, id);
    int byte = -1;
    if (request != NULL && request->status >= 0 && index >= 0 && (size_t)index < request->length) {
        byte = request->data[index];
    }
    SDL_UnlockMutex(g_lock);
    return byte;
}

void kui_http_free(KuiApp app, int id) {
    if (g_lock == NULL) return;
    SDL_LockMutex(g_lock);
    int index = find_index(id);
    KuiHttpRequest *request = index >= 0 && g_requests[index]->app == app ? g_requests[index] : NULL;
    if (request != NULL && request->status >= 0) {
        g_requests[index] = g_requests[--g_request_count];
    } else if (request != NULL) {
        request->abandoned = true;  /* still running: the backend frees it */
        request = NULL;
    }
    SDL_UnlockMutex(g_lock);
    request_free(request);
}

void kui_http_shutdown(KuiApp app) {
    if (g_lock == NULL) return;
    SDL_LockMutex(g_lock);
    for (int i = g_request_count - 1; i >= 0; i--) {
        KuiHttpRequest *request = g_requests[i];
        if (request->app != app) continue;
        if (request->status >= 0) {
            g_requests[i] = g_requests[--g_request_count];
            request_free(request);
        } else {
            request->abandoned = true;
        }
    }
    SDL_UnlockMutex(g_lock);
    kui_loopback_stop(app);
}

/* ---- libcurl and Android backends ---- */

#if !defined(__APPLE__) && !defined(_WIN32)
#if defined(KUI_HAVE_CURL) || defined(__ANDROID__)

typedef struct {
    unsigned char *data;
    size_t length;
    size_t cap;
    FILE *file;
    KuiHttpRequest *request; /* counts the body's bytes */
} Sink;

static size_t sink_write(char *chunk, size_t size, size_t count, void *user) {
    Sink *sink = user;
    size_t bytes = size * count;
    if (sink->request != NULL && !kui_http_progress(sink->request, bytes)) return 0;
    if (sink->file != NULL) return fwrite(chunk, 1, bytes, sink->file);
    if (sink->length + bytes > sink->cap) {
        size_t cap = sink->cap == 0 ? 16384 : sink->cap;
        while (cap < sink->length + bytes) cap *= 2;
        unsigned char *grown = realloc(sink->data, cap);
        if (grown == NULL) return 0;
        sink->data = grown;
        sink->cap = cap;
    }
    memcpy(sink->data + sink->length, chunk, bytes);
    sink->length += bytes;
    return bytes;
}

#if defined(__ANDROID__)
/* Sends the request and fills the body and the headers. The HTTP status, or 0 for a failure. */
static int transfer(KuiHttpRequest *request, Sink *body, Sink *headers) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    if (env == NULL || (*env)->PushLocalFrame(env, 24) != 0) return 0;
    int status = 0;
    jclass type = java_class(env, "org.libsdl.app.KestrelRequest");
    jobject sent = NULL;
    if (type != NULL) {
        jmethodID open = (*env)->GetStaticMethodID(env, type, "open", "([B[B[B[B[B)Lorg/libsdl/app/KestrelRequest;");
        sent = (*env)->CallStaticObjectMethod(env, type, open, java_bytes(env, request->method, strlen(request->method)),
                                              java_bytes(env, request->url, strlen(request->url)),
                                              java_bytes(env, request->headers, strlen(request->headers)),
                                              request->body != NULL ? java_bytes(env, request->body, strlen(request->body)) : NULL,
                                              java_pin(env, &request->pin));
    }
    if (!java_failed(env) && sent != NULL) {
        jbyteArray lines = (*env)->CallObjectMethod(env, sent, (*env)->GetMethodID(env, type, "headers", "()[B"));
        bool whole = !java_failed(env) && lines != NULL;
        if (whole) {
            jsize length = (*env)->GetArrayLength(env, lines);
            jbyte *text = (*env)->GetByteArrayElements(env, lines, NULL);
            whole = text != NULL && sink_write((char *)text, 1, (size_t)length, headers) == (size_t)length;
            if (text != NULL) (*env)->ReleaseByteArrayElements(env, lines, text, JNI_ABORT);
        }
        jmethodID read = (*env)->GetMethodID(env, type, "read", "([B)I");
        jbyteArray chunk = (*env)->NewByteArray(env, 16384);
        while (whole && chunk != NULL) {
            char bytes[16384];
            jint got = (*env)->CallIntMethod(env, sent, read, chunk);
            if (java_failed(env)) whole = false;
            else if (got < 0) break;
            else {
                (*env)->GetByteArrayRegion(env, chunk, 0, got, (jbyte *)bytes);
                whole = sink_write(bytes, 1, (size_t)got, body) == (size_t)got;
            }
        }
        if (whole) status = (*env)->CallIntMethod(env, sent, (*env)->GetMethodID(env, type, "status", "()I"));
        (*env)->CallVoidMethod(env, sent, (*env)->GetMethodID(env, type, "close", "(Z)V"), (jboolean)whole);
    }
    java_failed(env);
    (*env)->PopLocalFrame(env, NULL);
    return status;
}
#else
#include "net/pin_curl.h"
#include "net/failure.h"

#if LIBCURL_VERSION_NUM >= 0x075000
/* Runs after each connection and before the request, also for a redirect. */
static int check_certificate(void *user, char *to, char *from, int to_port, int from_port) {
    (void)to; (void)from; (void)to_port; (void)from_port;
    void **both = user;
    return pin_accepts(both[0], both[1]) ? CURL_PREREQFUNC_OK : CURL_PREREQFUNC_ABORT;
}
#endif

/* Sends the request and fills the body and the headers. The HTTP status, or 0 for a failure. */
static int transfer(KuiHttpRequest *request, Sink *body, Sink *headers) {
    CURL *curl = curl_easy_init();
    if (curl == NULL) return 0;
    long status = 0;
    struct curl_slist *list = NULL;
    const char *line = request->headers;
    while (line != NULL && *line != '\0') {
        const char *end = strchr(line, '\n');
        size_t length = end != NULL ? (size_t)(end - line) : strlen(line);
        if (length > 0 && length < 4096) {
            char header[4096];
            memcpy(header, line, length);
            header[length] = '\0';
            list = curl_slist_append(list, header);
        }
        line = end != NULL ? end + 1 : NULL;
    }
    curl_easy_setopt(curl, CURLOPT_URL, request->url);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, request->method);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    /* A redirect from https to http would send the request, and any token in it, unencrypted. */
    bool secure = SDL_strncasecmp(request->url, "https:", 6) == 0;
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, secure ? "https" : "http,https");
#else
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, (long)(secure ? CURLPROTO_HTTPS : CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
    /* Sixty seconds without data, as on Apple platforms: a large download may take longer. */
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, sink_write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, body);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, sink_write);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, headers);
    if (request->body != NULL) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request->body);
    } else if (strcmp(request->method, "PUT") == 0 || strcmp(request->method, "POST") == 0) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, "");
    }
    bool ready = true;
    void *checked[2] = {curl, &request->pin};
    if (request->pin.kind == KUI_PIN_SET) {
        /* Before curl 7.80 nothing can look between the connection and the request, so none is sent. */
#if LIBCURL_VERSION_NUM >= 0x075000
        ready = pin_prepare(curl) && curl_easy_setopt(curl, CURLOPT_PREREQFUNCTION, check_certificate) == CURLE_OK &&
                curl_easy_setopt(curl, CURLOPT_PREREQDATA, checked) == CURLE_OK;
#else
        (void)checked;
        ready = false;
#endif
    }
    CURLcode result = ready ? curl_easy_perform(curl) : CURLE_FAILED_INIT;
    if (result == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    else request->failure = failure_of(result);
    curl_slist_free_all(list);
    curl_easy_cleanup(curl);
    return (int)status;
}
#endif

static SDL_Semaphore *g_slots;

static int transfer_main(void *data) {
    KuiHttpRequest *request = data;
    SDL_WaitSemaphore(g_slots);
    Sink sink = {.request = request};
    Sink headers = {0};
    char temp_path[1100] = {0};
    if (request->save_path != NULL) {
        snprintf(temp_path, sizeof(temp_path), "%s.part", request->save_path);
        sink.file = fopen(temp_path, "wb");
    }
    int status = request->save_path == NULL || sink.file != NULL ? transfer(request, &sink, &headers) : 0;
    if (sink.file != NULL) {
        fclose(sink.file);
        if (status >= 200 && status < 300) rename(temp_path, request->save_path);
        else remove(temp_path);
    }
    SDL_SignalSemaphore(g_slots);
    kui_http_finish(request, status, sink.data, sink.length,
                    (const char *)headers.data, headers.length);
    free(headers.data);
    free(sink.data);
    return 0;
}

void kui_http_backend_start(KuiHttpRequest *request) {
    static bool started;
    if (!started) {
#if !defined(__ANDROID__)
        curl_global_init(CURL_GLOBAL_DEFAULT);
#endif
        g_slots = SDL_CreateSemaphore(6);
        started = true;
    }
    SDL_Thread *thread = SDL_CreateThread(transfer_main, "kui-http", request);
    if (thread == NULL) kui_http_finish(request, 0, NULL, 0, NULL, 0);
    else SDL_DetachThread(thread);
}
#else
void kui_http_backend_start(KuiHttpRequest *request) {
    kui_http_finish(request, 0, NULL, 0, NULL, 0);
}
#endif
#endif

/* ---- loopback listener ---- */

typedef struct {
    KuiApp app;
    int msg;
    int port;
    char *reply;
    char target[4096];
    kui_socket server;
    SDL_AtomicInt stop;
    SDL_AtomicInt done;
    SDL_Thread *thread;
} Loopback;

static Loopback *g_loopback;

static int loopback_main(void *data) {
    Loopback *loop = data;
    kui_socket server = loop->server;
    while (SDL_GetAtomicInt(&loop->stop) == 0) {
        fd_set read_set;
        FD_ZERO(&read_set);
        FD_SET(server, &read_set);
        struct timeval wait = {0, 200000};
        if (select((int)server + 1, &read_set, NULL, NULL, &wait) <= 0) continue;
        kui_socket client = accept(server, NULL, NULL);
        if (client == KUI_BAD_SOCKET) continue;
        char buffer[8192];
        int used = 0;
        while (used < (int)sizeof(buffer) - 1) {
            int got = (int)recv(client, buffer + used, (int)sizeof(buffer) - 1 - used, 0);
            if (got <= 0) break;
            used += got;
            buffer[used] = '\0';
            if (strstr(buffer, "\r\n\r\n") != NULL) break;
        }
        buffer[used] = '\0';
        /* "GET /callback?code=... HTTP/1.1" */
        char *start = strchr(buffer, ' ');
        char *end = start != NULL ? strchr(start + 1, ' ') : NULL;
        bool wanted = start != NULL && end != NULL && strncmp(start + 1, "/favicon", 8) != 0;
        const char *body = wanted ? loop->reply : "";
        char head[256];
        snprintf(head, sizeof(head),
                 "HTTP/1.1 %s\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %zu\r\n"
                 "Connection: close\r\n\r\n", wanted ? "200 OK" : "404 Not Found", strlen(body));
        send(client, head, (int)strlen(head), 0);
        send(client, body, (int)strlen(body), 0);
        kui_close_socket(client);
        if (wanted) {
            size_t length = (size_t)(end - start - 1);
            if (length >= sizeof(loop->target)) length = sizeof(loop->target) - 1;
            memcpy(loop->target, start + 1, length);
            loop->target[length] = '\0';
            SDL_SetAtomicInt(&loop->done, 1);
            kui_app_post(loop->app, loop->msg, NULL);
            kui_wake(loop->app);
            break;
        }
    }
    kui_close_socket(server);
    SDL_SetAtomicInt(&loop->done, 1);
    return 0;
}

/* Listens before the caller opens a browser, so a taken port is known at once. */
static kui_socket loopback_listen(int *port) {
#if defined(_WIN32)
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    kui_socket server = socket(AF_INET, SOCK_STREAM, 0);
    if (server == KUI_BAD_SOCKET) return server;
    int yes = 1;
#if defined(_WIN32)
    /* On Windows SO_REUSEADDR would let another program take the port too. */
    setsockopt(server, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&yes, sizeof(yes));
#else
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif
    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons((unsigned short)*port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof(address);
    if (bind(server, (struct sockaddr *)&address, sizeof(address)) != 0 || listen(server, 4) != 0 ||
        getsockname(server, (struct sockaddr *)&address, &length) != 0) {
        kui_close_socket(server);
        return KUI_BAD_SOCKET;
    }
    *port = ntohs(address.sin_port);
    return server;
}

bool kui_loopback_start(KuiApp app, int port, int msg, const char *reply_html) {
    if (app == 0 || port < 0 || port > 65535) return false;
    kui_loopback_stop(app);
    kui_socket server = loopback_listen(&port);
    if (server == KUI_BAD_SOCKET) return false;
    Loopback *loop = calloc(1, sizeof(*loop));
    if (loop == NULL) {
        kui_close_socket(server);
        return false;
    }
    loop->server = server;
    loop->app = app;
    loop->msg = msg;
    loop->port = port;
    loop->reply = copy(reply_html != NULL ? reply_html : "");
    loop->thread = SDL_CreateThread(loopback_main, "kui-loopback", loop);
    if (loop->thread == NULL) {
        kui_close_socket(server);
        free(loop->reply);
        free(loop);
        return false;
    }
    g_loopback = loop;
    return true;
}

static const char *loopback_target(KuiApp app) {
    if (g_loopback == NULL || g_loopback->app != app || SDL_GetAtomicInt(&g_loopback->done) == 0) return "";
    return g_loopback->target;
}

int kui_loopback_port(KuiApp app) {
    return g_loopback != NULL && g_loopback->app == app ? g_loopback->port : 0;
}

int kui_loopback_length(KuiApp app) { return (int)strlen(loopback_target(app)); }

int kui_loopback_byte(KuiApp app, int index) {
    const char *target = loopback_target(app);
    return index >= 0 && (size_t)index < strlen(target) ? (unsigned char)target[index] : -1;
}

void kui_loopback_stop(KuiApp app) {
    Loopback *loop = g_loopback;
    if (loop == NULL || loop->app != app) return;
    SDL_SetAtomicInt(&loop->stop, 1);
    SDL_WaitThread(loop->thread, NULL);
    free(loop->reply);
    free(loop);
    g_loopback = NULL;
}

bool kui_signin_open(KuiApp app, const char *url, const char *scheme) {
#if defined(SDL_PLATFORM_IOS)
    if (url == NULL || scheme == NULL || kui_app_headless(app)) return false;
    return kui_signin_sheet(app, url, scheme);
#else
    (void)scheme;
    return kui_open_url(app, url);
#endif
}

/* ---- cache folder ---- */

/* A per-app folder for downloaded files, created on first use; the path ends with a slash.
 * Read byte by byte; -1 past the end. */
int kui_cache_dir_byte(const char *app_name, int index) {
    static char path[1024];
    static char name[128];
    if (app_name == NULL) return -1;
    if (path[0] == '\0' || strcmp(name, app_name) != 0) {
        char *base = kui_app_folder(app_name);
        if (base == NULL) return -1;
        snprintf(path, sizeof(path), "%scache/", base);
        SDL_free(base);
        SDL_CreateDirectory(path);
#if defined(__APPLE__)
        /* Files that a server still has don't belong in Time Machine or iCloud. The App Store asks for this too. */
        CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), true);
        if (url != NULL) {
            CFURLSetResourcePropertyForKey(url, kCFURLIsExcludedFromBackupKey, kCFBooleanTrue, NULL);
            CFRelease(url);
        }
#endif
        snprintf(name, sizeof(name), "%s", app_name);
    }
    return index >= 0 && (size_t)index < strlen(path) ? (unsigned char)path[index] : -1;
}

/* Persistent per-app data documents, separate from the disposable download cache. */
int kui_data_dir_byte(const char *app_name, int index) {
    static char path[1024];
    static char name[128];
    if (app_name == NULL) return -1;
    if (path[0] == '\0' || strcmp(name, app_name) != 0) {
        const char *override = getenv("KUI_DATA_DIR");
        if (override != NULL && override[0] != '\0') {
            size_t length = strlen(override);
            if (length + 2 > sizeof(path)) return -1;
            memcpy(path, override, length);
            if (override[length - 1] != '/' && override[length - 1] != '\\') {
                path[length] = '/';
                path[length + 1] = '\0';
            }
            SDL_CreateDirectory(path);
        } else {
            char *base = kui_app_folder(app_name);
            if (base == NULL) return -1;
            snprintf(path, sizeof(path), "%sdocuments/", base);
            SDL_free(base);
            SDL_CreateDirectory(path);
        }
        snprintf(name, sizeof(name), "%s", app_name);
    }
    return index >= 0 && (size_t)index < strlen(path) ? (unsigned char)path[index] : -1;
}

/* ---- secure random ---- */

#if defined(_WIN32)
#include <bcrypt.h>
#elif defined(__APPLE__) || defined(__ANDROID__) || defined(__FreeBSD__) || defined(__OpenBSD__)
#include <stdlib.h>  /* arc4random_buf */
#else
#include <sys/random.h>
#endif

/* One byte from the operating system's cryptographic generator, for keys and OAuth verifiers. */
int kui_secure_random_byte(void) {
    unsigned char byte = 0;
#if defined(_WIN32)
    if (BCryptGenRandom(NULL, &byte, 1, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return -1;
#elif defined(__APPLE__) || defined(__ANDROID__) || defined(__FreeBSD__) || defined(__OpenBSD__)
    arc4random_buf(&byte, 1);
#else
    if (getrandom(&byte, 1, 0) != 1) return -1;
#endif
    return byte;
}
