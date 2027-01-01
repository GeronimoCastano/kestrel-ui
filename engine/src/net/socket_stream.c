/* Live connections where no system library speaks WebSocket: the handshake and the frames of
 * RFC 6455 over a byte stream that already has TLS. libcurl gives the stream, and on Android
 * the system does (KestrelSocket.java).
 *
 * Two threads serve one connection. The first connects and reads. The second writes, so the
 * app never waits for the network, and it pings a silent server. */
#include "net/java.h"
#include "net/socket.h"

#if (!defined(__APPLE__) || defined(KUI_SOCKET_STREAM_TEST)) && !defined(_WIN32)

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* An app that queues this much for a server that does not read loses the connection. */
#define UNSENT_MAX (4 * KUI_SOCKET_MESSAGE_MAX)

typedef struct Stream Stream;
/* Connects to the host of `url` and waits for it. NULL when that fails or `quit` is set. `stranger` tells that
 * the server showed another certificate than the pinned one. */
static Stream *stream_open(const char *url, const KuiPin *pin, SDL_AtomicInt *quit, bool *stranger, int *failure);
/* Waits for bytes. 0 or less: the stream ended, or was silent for KUI_SOCKET_SILENT_MS. */
static int stream_read(Stream *stream, char *out, int cap);
static bool stream_write(Stream *stream, const char *data, size_t length);
/* Ends a read and a write that wait in other threads. */
static void stream_cut(Stream *stream);
static void stream_free(Stream *stream);

typedef struct {
    char *data;
    size_t length, cap;
} Bytes;

typedef struct {
    Stream *stream;
    SDL_AtomicInt quit;
    SDL_Mutex *lock;
    SDL_Condition *changed;
    /* Under the lock. */
    Bytes out;
    bool talking;  /* the server agreed, so a goodbye is polite */
    bool closing;  /* our close frame is in `out` or left already */
    bool finished; /* the writer ended */
    bool over;     /* the reader ended, so the writer sends what waits and stops */
    /* The reader's. */
    Bytes in, message;
    bool in_message;
    int code;
    char reason[126];
} Socket;

static bool bytes_add(Bytes *bytes, const void *data, size_t length) {
    if (bytes->length + length + 1 > bytes->cap) {
        size_t cap = bytes->cap == 0 ? 1024 : bytes->cap;
        while (cap < bytes->length + length + 1) cap *= 2;
        char *grown = realloc(bytes->data, cap);
        if (grown == NULL) return false;
        bytes->data = grown;
        bytes->cap = cap;
    }
    if (length > 0) memcpy(bytes->data + bytes->length, data, length);
    bytes->length += length;
    bytes->data[bytes->length] = '\0';
    return true;
}

/* Queues one frame. The mask has to be unpredictable, so nobody can choose the bytes on the
 * wire. Callers hold the lock. */
static void frame(Socket *socket, int kind, const char *data, size_t length) {
    unsigned char head[14] = {(unsigned char)(128 | kind)};
    size_t used = 2;
    if (length < 126) {
        head[1] = (unsigned char)(128 | length);
    } else if (length < 65536) {
        head[1] = 128 | 126;
        head[2] = (unsigned char)(length >> 8);
        head[3] = (unsigned char)length;
        used = 4;
    } else {
        head[1] = 128 | 127;
        for (int i = 0; i < 8; i++) head[2 + i] = (unsigned char)((uint64_t)length >> (56 - 8 * i));
        used = 10;
    }
    unsigned char *mask = head + used;
    for (int i = 0; i < 4; i++) mask[i] = (unsigned char)kui_secure_random_byte();
    size_t start = socket->out.length;
    if (!bytes_add(&socket->out, head, used + 4) || !bytes_add(&socket->out, data, length)) {
        socket->out.length = start;
        return;
    }
    char *body = socket->out.data + start + used + 4;
    for (size_t i = 0; i < length; i++) body[i] ^= (char)mask[i & 3];
    SDL_BroadcastCondition(socket->changed);
}

static void say_goodbye(Socket *socket, int code, const char *reason) {
    char body[125] = {(char)(code >> 8), (char)code};
    size_t length = SDL_strlcpy(body + 2, reason, sizeof(body) - 2);
    if (!socket->closing) frame(socket, 8, body, code != 0 ? length + 2 : 0);
    socket->closing = true;
    SDL_BroadcastCondition(socket->changed);
}

/* Ends the reading with a reason that the app sees. Always false. */
static bool refuse(Socket *socket, int code, const char *reason) {
    socket->code = code;
    SDL_strlcpy(socket->reason, reason, sizeof(socket->reason));
    SDL_LockMutex(socket->lock);
    say_goodbye(socket, code, reason);
    SDL_UnlockMutex(socket->lock);
    return false;
}

static bool valid_utf8(const char *text, size_t length) {
    for (const char *end = text + length; text < end;) {
        size_t left = (size_t)(end - text);
        if (*text == '\0') { text++; continue; }
        const char *at = text;
        Uint32 point = SDL_StepUTF8(&text, &left);
        /* SDL gives U+FFFD for a bad byte; the real character is EF BF BD. */
        if (point == 0xfffd && !(text - at == 3 && memcmp(at, "\xef\xbf\xbd", 3) == 0)) return false;
        if (point == 0) return false;
    }
    return true;
}

/* Handles the whole frames in `in`. False ends the connection. */
static bool take_frames(KuiSocket *live, Socket *socket) {
    size_t at = 0;
    bool going = true;
    while (going) {
        const unsigned char *head = (const unsigned char *)socket->in.data + at;
        size_t left = socket->in.length - at, used = 2;
        if (left < 2) break;
        int kind = head[0] & 15;
        bool final = (head[0] & 128) != 0;
        uint64_t size = head[1] & 127;
        if ((head[0] & 112) != 0 || (head[1] & 128) != 0 ||
            (kind >= 8 ? kind > 10 || !final || size > 125 : kind > 2 || (kind == 0) != socket->in_message)) {
            going = refuse(socket, 1002, "a frame breaks the protocol");
            break;
        }
        if (size > 125) {
            used = size == 126 ? 4 : 10;
            if (left < used) break;
            size = 0;
            for (size_t i = 2; i < used; i++) size = size << 8 | head[i];
        }
        if (size > KUI_SOCKET_MESSAGE_MAX || socket->message.length + size > KUI_SOCKET_MESSAGE_MAX) {
            going = refuse(socket, 1009, "a message is larger than 16 MB");
            break;
        }
        if (left - used < size) break;
        const char *body = (const char *)head + used;
        at += used + (size_t)size;
        if (kind == 9) {
            SDL_LockMutex(socket->lock);
            /* A server must not make the app keep answers that it never reads. */
            if (!socket->closing && socket->out.length < 65536) frame(socket, 10, body, (size_t)size);
            SDL_UnlockMutex(socket->lock);
        } else if (kind == 8) {
            socket->code = size >= 2 ? (unsigned char)body[0] << 8 | (unsigned char)body[1] : 1005;
            if (size > 2 && valid_utf8(body + 2, (size_t)size - 2)) memcpy(socket->reason, body + 2, (size_t)size - 2);
            SDL_LockMutex(socket->lock);
            say_goodbye(socket, size >= 2 ? socket->code : 0, "");
            SDL_UnlockMutex(socket->lock);
            going = false;
        } else if (kind == 2) {
            going = refuse(socket, 1003, "this app reads text messages only");
        } else if (kind < 2) {
            if (!bytes_add(&socket->message, body, (size_t)size)) going = refuse(socket, 1009, "no memory is left");
            socket->in_message = !final;
            if (going && final) {
                if (!valid_utf8(socket->message.data, socket->message.length)) going = refuse(socket, 1007, "a message is not valid UTF-8");
                else if (!kui_socket_arrived(live, socket->message.data, socket->message.length))
                    going = refuse(socket, 1001, "the app does not read its messages");
                socket->message.length = 0;
            }
        }
    }
    if (at > 0) memmove(socket->in.data, socket->in.data + at, socket->in.length - at);
    socket->in.length -= at;
    return going;
}

static int writer_main(void *data) {
    Socket *socket = data;
    bool ok = true;
    SDL_LockMutex(socket->lock);
    while (ok) {
        if (socket->out.length > 0) {
            Bytes now = socket->out;
            socket->out = (Bytes){0};
            SDL_UnlockMutex(socket->lock);
            ok = stream_write(socket->stream, now.data, now.length);
            free(now.data);
            SDL_LockMutex(socket->lock);
            continue;
        }
        if (socket->over) break;
        if (socket->closing) {
            /* The server answers with its own goodbye. It gets a moment for that. */
            if (!SDL_WaitConditionTimeout(socket->changed, socket->lock, KUI_SOCKET_CLOSE_MS) && !socket->over) break;
        } else if (!SDL_WaitConditionTimeout(socket->changed, socket->lock, KUI_SOCKET_PING_MS) && !socket->closing) {
            /* A phone keeps no connection for an app behind another one: each ping would wake its radio. */
            if (kui_app_behind()) break;
            frame(socket, 9, "", 0);
        }
    }
    socket->finished = true;
    if (!socket->over) stream_cut(socket->stream);
    SDL_BroadcastCondition(socket->changed);
    SDL_UnlockMutex(socket->lock);
    return 0;
}

static void base64(const unsigned char *data, size_t length, char *out) {
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < length; i += 3) {
        Uint32 three = (Uint32)data[i] << 16 | (i + 1 < length ? (Uint32)data[i + 1] << 8 : 0) | (i + 2 < length ? data[i + 2] : 0);
        for (int j = 0; j < 4; j++) *out++ = i + (size_t)j > length ? '=' : letters[three >> (18 - 6 * j) & 63];
    }
    *out = '\0';
}

static Uint32 turn(Uint32 value, int by) { return value << by | value >> (32 - by); }

/* What a server that speaks the protocol answers to `key`: base64(SHA-1(key + a fixed text)).
 * It protects nothing, so SHA-1's weakness does not matter here. */
static void accept_value(const char *key, char out[29]) {
    unsigned char block[128] = {0};
    Uint32 state[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    memcpy(block, key, 24);
    memcpy(block + 24, "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", 36);
    block[60] = 128;
    block[126] = 60 * 8 >> 8;
    block[127] = (unsigned char)(60 * 8);
    for (int part = 0; part < 2; part++) {
        Uint32 w[80], a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
        for (int i = 0; i < 16; i++) {
            const unsigned char *at = block + 64 * part + 4 * i;
            w[i] = (Uint32)at[0] << 24 | (Uint32)at[1] << 16 | (Uint32)at[2] << 8 | at[3];
        }
        for (int i = 16; i < 80; i++) w[i] = turn(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        for (int i = 0; i < 80; i++) {
            Uint32 mixed = i < 20 ? ((b & c) | (~b & d)) + 0x5a827999 : i < 40 ? (b ^ c ^ d) + 0x6ed9eba1
                : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8f1bbcdc : (b ^ c ^ d) + 0xca62c1d6;
            Uint32 next = turn(a, 5) + mixed + e + w[i];
            e = d; d = c; c = turn(b, 30); b = a; a = next;
        }
        state[0] += a; state[1] += b; state[2] += c; state[3] += d; state[4] += e;
    }
    unsigned char digest[20];
    for (int i = 0; i < 20; i++) digest[i] = (unsigned char)(state[i / 4] >> (24 - 8 * (i % 4)));
    base64(digest, 20, out);
}

/* Asks for a live connection. True when the server agrees. */
static bool handshake(KuiSocket *live, Socket *socket) {
    unsigned char random[16];
    char key[25], expected[29];
    for (int i = 0; i < 16; i++) random[i] = (unsigned char)kui_secure_random_byte();
    base64(random, 16, key);
    accept_value(key, expected);
    const char *host = strstr(live->url, "://") + 3;
    int host_length = (int)strcspn(host, "/?");
    const char *path = host + host_length;
    Bytes ask = {0};
    char *head = NULL;
    bool ok = SDL_asprintf(&head, "GET %s%s HTTP/1.1\r\nHost: %.*s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                           "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: %s\r\n",
                           path[0] == '/' ? "" : "/", path, host_length, host, key) > 0;
    ok = ok && bytes_add(&ask, head, strlen(head));
    SDL_free(head);
    for (const char *line = live->headers; ok && *line != '\0';) {
        size_t length = strcspn(line, "\r\n");
        if (length > 0) ok = bytes_add(&ask, line, length) && bytes_add(&ask, "\r\n", 2);
        line += length + (line[length] != '\0');
    }
    ok = ok && bytes_add(&ask, "\r\n", 2) && stream_write(socket->stream, ask.data, ask.length);
    free(ask.data);
    char *end = NULL;
    while (ok && end == NULL) {
        char chunk[4096];
        int got = stream_read(socket->stream, chunk, sizeof(chunk));
        ok = got > 0 && socket->in.length < 65536 && bytes_add(&socket->in, chunk, (size_t)got);
        if (ok) end = strstr(socket->in.data, "\r\n\r\n");
    }
    int status = 0;
    if (!ok || sscanf(socket->in.data, "HTTP/1.%*1[01] %3d", &status) != 1) return false;
    if (status != 101) {
        socket->code = status;
        return false;
    }
    bool accepted = false;
    for (char *line = strstr(socket->in.data, "\r\n") + 2; line < end + 2; line = strstr(line, "\r\n") + 2) {
        if (SDL_strncasecmp(line, "Sec-WebSocket-Accept:", 21) != 0) continue;
        const char *value = line + 21 + strspn(line + 21, " \t");
        accepted = strncmp(value, expected, 28) == 0 && strspn(value + 28, " \t\r") > 0;
    }
    size_t used = (size_t)(end + 4 - socket->in.data);
    memmove(socket->in.data, end + 4, socket->in.length - used);
    socket->in.length -= used;
    return accepted;
}

static int reader_main(void *data) {
    KuiSocket *live = data;
    Socket *socket = live->backend;
    SDL_Thread *writer = NULL;
    bool stranger = false;
    Stream *stream = stream_open(live->url, &live->pin, &socket->quit, &stranger, &live->failure);
    if (stranger) socket->code = KUI_SOCKET_WRONG_CERTIFICATE;
    SDL_LockMutex(socket->lock);
    socket->stream = stream;
    SDL_UnlockMutex(socket->lock);
    if (stream != NULL && SDL_GetAtomicInt(&socket->quit) == 0 && handshake(live, socket)) {
        SDL_LockMutex(socket->lock);
        socket->talking = true;
        SDL_UnlockMutex(socket->lock);
        writer = SDL_CreateThread(writer_main, "kui-socket-out", socket);
        if (writer != NULL) kui_socket_opened(live);
        while (writer != NULL && take_frames(live, socket)) {
            char chunk[16384];
            int got = stream_read(stream, chunk, sizeof(chunk));
            if (got <= 0 || !bytes_add(&socket->in, chunk, (size_t)got)) break;
        }
    }
    if (writer != NULL) {
        SDL_LockMutex(socket->lock);
        socket->over = true;
        SDL_BroadcastCondition(socket->changed);
        if (!socket->finished) SDL_WaitConditionTimeout(socket->changed, socket->lock, KUI_SOCKET_CLOSE_MS);
        if (!socket->finished) stream_cut(stream);
        SDL_UnlockMutex(socket->lock);
        SDL_WaitThread(writer, NULL);
    }
    SDL_LockMutex(socket->lock);
    socket->stream = NULL;
    socket->over = true;
    SDL_UnlockMutex(socket->lock);
    if (stream != NULL) stream_free(stream);
    kui_socket_over(live, socket->code, socket->reason, strlen(socket->reason));
    return 0;
}

void kui_socket_backend_start(KuiSocket *live) {
    Socket *socket = calloc(1, sizeof(*socket));
    if (socket != NULL) {
        socket->lock = SDL_CreateMutex();
        socket->changed = SDL_CreateCondition();
        live->backend = socket;
        SDL_Thread *thread = SDL_CreateThread(reader_main, "kui-socket-in", live);
        if (thread != NULL) {
            SDL_DetachThread(thread);
            return;
        }
    }
    kui_socket_over(live, 0, "", 0);
}

void kui_socket_backend_send(KuiSocket *live, const char *text, size_t length) {
    Socket *socket = live->backend;
    SDL_LockMutex(socket->lock);
    if (socket->out.length > UNSENT_MAX && socket->stream != NULL) stream_cut(socket->stream);
    else if (!socket->closing && !socket->over) frame(socket, 1, text, length);
    SDL_UnlockMutex(socket->lock);
}

void kui_socket_backend_close(KuiSocket *live) {
    Socket *socket = live->backend;
    if (socket == NULL) return;
    SDL_SetAtomicInt(&socket->quit, 1);
    SDL_LockMutex(socket->lock);
    say_goodbye(socket, 1000, "");
    if (!socket->talking && socket->stream != NULL) stream_cut(socket->stream);
    SDL_UnlockMutex(socket->lock);
}

void kui_socket_backend_free(KuiSocket *live) {
    Socket *socket = live->backend;
    SDL_DestroyCondition(socket->changed);
    SDL_DestroyMutex(socket->lock);
    free(socket->out.data);
    free(socket->in.data);
    free(socket->message.data);
    free(socket);
}

#if defined(__ANDROID__)

struct Stream {
    jobject socket; /* a KestrelSocket, held for every thread */
    jmethodID read, write, cut, close;
};

static Stream *stream_open(const char *url, const KuiPin *pin, SDL_AtomicInt *quit, bool *stranger, int *failure) {
    (void)failure;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    Stream *stream = calloc(1, sizeof(*stream));
    if (stream == NULL || env == NULL || SDL_GetAtomicInt(quit) != 0 || (*env)->PushLocalFrame(env, 16) != 0) {
        free(stream);
        return NULL;
    }
    jclass type = java_class(env, "org.libsdl.app.KestrelSocket");
    if (type != NULL) {
        jmethodID open = (*env)->GetStaticMethodID(env, type, "open", "([BI[B)Lorg/libsdl/app/KestrelSocket;");
        jobject socket = (*env)->CallStaticObjectMethod(env, type, open, java_bytes(env, url, strlen(url)), (jint)KUI_SOCKET_SILENT_MS,
                                                         java_pin(env, pin));
        bool failed = java_failed(env);
        *stranger = !failed && socket == NULL;
        if (!failed && socket != NULL) {
            stream->read = (*env)->GetMethodID(env, type, "read", "([B)I");
            stream->write = (*env)->GetMethodID(env, type, "write", "([B)V");
            stream->cut = (*env)->GetMethodID(env, type, "cut", "()V");
            stream->close = (*env)->GetMethodID(env, type, "close", "()V");
            stream->socket = (*env)->NewGlobalRef(env, socket);
        }
    }
    (*env)->PopLocalFrame(env, NULL);
    if (stream->socket != NULL) return stream;
    free(stream);
    return NULL;
}

static int stream_read(Stream *stream, char *out, int cap) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jbyteArray chunk = (*env)->NewByteArray(env, cap);
    if (chunk == NULL) return java_failed(env) ? -1 : 0;
    int got = (*env)->CallIntMethod(env, stream->socket, stream->read, chunk);
    if (java_failed(env)) got = -1;
    if (got > 0) (*env)->GetByteArrayRegion(env, chunk, 0, got, (jbyte *)out);
    (*env)->DeleteLocalRef(env, chunk);
    return got;
}

static bool stream_write(Stream *stream, const char *data, size_t length) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    while (length > 0) {
        size_t part = length < 65536 ? length : 65536;
        jbyteArray bytes = java_bytes(env, data, part);
        if (bytes != NULL) (*env)->CallVoidMethod(env, stream->socket, stream->write, bytes);
        if (java_failed(env) || bytes == NULL) return false;
        (*env)->DeleteLocalRef(env, bytes);
        data += part;
        length -= part;
    }
    return true;
}

static void stream_cut(Stream *stream) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    (*env)->CallVoidMethod(env, stream->socket, stream->cut);
    java_failed(env);
}

static void stream_free(Stream *stream) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    (*env)->CallVoidMethod(env, stream->socket, stream->close);
    java_failed(env);
    (*env)->DeleteGlobalRef(env, stream->socket);
    free(stream);
}

#elif defined(KUI_HAVE_CURL)

#include "net/pin_curl.h"
#include "net/failure.h"
#include <poll.h>
#include <sys/socket.h>

struct Stream {
    CURL *curl;
    SDL_Mutex *lock; /* a curl handle serves one thread at a time */
    curl_socket_t socket;
};

static int stop_when_told(void *quit, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d) {
    (void)a; (void)b; (void)c; (void)d;
    return SDL_GetAtomicInt(quit);
}

static Stream *stream_open(const char *url, const KuiPin *pin, SDL_AtomicInt *quit, bool *stranger, int *failure) {
    Stream *stream = calloc(1, sizeof(*stream));
    if (stream == NULL) return NULL;
    stream->lock = SDL_CreateMutex();
    stream->socket = CURL_SOCKET_BAD;
    CURL *curl = stream->curl = curl_easy_init();
    if (curl != NULL) {
        curl_easy_setopt(curl, CURLOPT_URL, url);
        curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
        curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1);
        curl_easy_setopt(curl, CURLOPT_HTTPPROXYTUNNEL, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 60L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, stop_when_told);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, quit);
        bool pinned = pin->kind != KUI_PIN_NONE;
        CURLcode result = !pinned || pin_prepare(curl) ? curl_easy_perform(curl) : CURLE_FAILED_INIT;
        if (result != CURLE_OK) *failure = failure_of(result);
        else {
            /* Only the TLS handshake has happened so far. */
            *stranger = pinned && !pin_accepts(curl, pin);
            if (!*stranger) curl_easy_getinfo(curl, CURLINFO_ACTIVESOCKET, &stream->socket);
        }
    }
    if (stream->socket != CURL_SOCKET_BAD) return stream;
    stream_free(stream);
    return NULL;
}

static bool wait_for(Stream *stream, short events) {
    struct pollfd wanted = {.fd = stream->socket, .events = events};
    return poll(&wanted, 1, KUI_SOCKET_SILENT_MS) > 0;
}

static int stream_read(Stream *stream, char *out, int cap) {
    for (;;) {
        size_t got = 0;
        SDL_LockMutex(stream->lock);
        CURLcode code = curl_easy_recv(stream->curl, out, (size_t)cap, &got);
        SDL_UnlockMutex(stream->lock);
        if (code == CURLE_OK) return (int)got;
        if (code != CURLE_AGAIN || !wait_for(stream, POLLIN)) return -1;
    }
}

static bool stream_write(Stream *stream, const char *data, size_t length) {
    while (length > 0) {
        size_t sent = 0;
        SDL_LockMutex(stream->lock);
        CURLcode code = curl_easy_send(stream->curl, data, length, &sent);
        SDL_UnlockMutex(stream->lock);
        if (code != CURLE_OK && code != CURLE_AGAIN) return false;
        if (code == CURLE_AGAIN && !wait_for(stream, POLLOUT)) return false;
        data += sent;
        length -= sent;
    }
    return true;
}

static void stream_cut(Stream *stream) { shutdown(stream->socket, SHUT_RDWR); }

static void stream_free(Stream *stream) {
    if (stream->curl != NULL) curl_easy_cleanup(stream->curl);
    SDL_DestroyMutex(stream->lock);
    free(stream);
}

#else

struct Stream { int unused; };
static Stream *stream_open(const char *url, const KuiPin *pin, SDL_AtomicInt *quit, bool *stranger, int *failure) {
    (void)failure;
    (void)url; (void)pin; (void)quit; (void)stranger;
    return NULL;
}
static int stream_read(Stream *stream, char *out, int cap) { (void)stream; (void)out; (void)cap; return -1; }
static bool stream_write(Stream *stream, const char *data, size_t length) { (void)stream; (void)data; (void)length; return false; }
static void stream_cut(Stream *stream) { (void)stream; }
static void stream_free(Stream *stream) { free(stream); }

#endif
#else
typedef int kui_socket_stream_unused; /* the system's library speaks WebSocket */
#endif
