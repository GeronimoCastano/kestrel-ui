/* Secure storage for tokens and passwords, the part that every platform shares. kui/secrets.kes is the
 * API that apps use.
 *
 * A headless run keeps values in memory and never reaches the system store, so a test cannot touch
 * someone's keychain. Any other run passes each operation to the platform's file, which uses the
 * system store. A store that is missing or refuses is an error. Nothing falls back to a plain file. */
#include "internal.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Zeroes through a volatile pointer, so the compiler cannot drop the writes as dead stores. */
void kui_secret_wipe(void *data, size_t length) {
    volatile unsigned char *bytes = data;
    while (length-- > 0) *bytes++ = 0;
}

/* Letters, digits, '.', '_' and '-' stay as they are. Every other byte becomes %xx in lower case, so the
 * output never holds a capital letter. A store that compares names without case, or a file system that
 * ignores case, then still keeps "Token" and "token" apart. The mapping is one to one. */
static bool plain(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
}

char *kui_secret_encode(const char *text) {
    static const char digits[] = "0123456789abcdef";
    size_t length = strlen(text), size = 1;
    for (size_t i = 0; i < length; i++) size += plain((unsigned char)text[i]) ? 1 : 3;
    char *out = malloc(size);
    if (out == NULL) return NULL;
    char *cursor = out;
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)text[i];
        if (plain(c)) {
            *cursor++ = (char)c;
        } else {
            *cursor++ = '%';
            *cursor++ = digits[c >> 4];
            *cursor++ = digits[c & 15];
        }
    }
    *cursor = '\0';
    return out;
}

/* An empty identifier names this program, as the preferences database does. */
static const char *identifier_of(const char *app, char *fallback, size_t size) {
    if (app != NULL && app[0] != '\0') return app;
    return program_name(fallback, size) ? fallback : NULL;
}

static char *copy_text(const char *text) {
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy != NULL) memcpy(copy, text, size);
    return copy;
}

/* A value is allocated with one extra zero byte, and it is wiped before its memory is released. */
static void forget_value(unsigned char *value, size_t length) {
    kui_secret_wipe(value, length + 1);
    free(value);
}

/* Headless values, kept until the process ends. The list grows on demand and has no fixed size. */
typedef struct {
    char *app;
    char *name;
    unsigned char *value;
    size_t length;
} MemorySecret;

static MemorySecret *g_memory;
static size_t g_memory_count, g_memory_capacity;

static size_t memory_find(const char *app, const char *name) {
    for (size_t i = 0; i < g_memory_count; i++) {
        if (strcmp(g_memory[i].app, app) == 0 && strcmp(g_memory[i].name, name) == 0) return i;
    }
    return g_memory_count;
}

static bool memory_write(const char *app, const char *name, const unsigned char *value, size_t length) {
    unsigned char *copy = malloc(length + 1);
    if (copy == NULL) return false;
    memcpy(copy, value, length);
    copy[length] = 0;
    size_t index = memory_find(app, name);
    if (index < g_memory_count) {
        MemorySecret *entry = &g_memory[index];
        forget_value(entry->value, entry->length);
        entry->value = copy;
        entry->length = length;
        return true;
    }
    if (g_memory_count == g_memory_capacity) {
        size_t capacity = g_memory_capacity == 0 ? 8 : g_memory_capacity * 2;
        MemorySecret *grown = realloc(g_memory, capacity * sizeof(*grown));
        if (grown == NULL) {
            forget_value(copy, length);
            return false;
        }
        g_memory = grown;
        g_memory_capacity = capacity;
    }
    MemorySecret entry = {copy_text(app), copy_text(name), copy, length};
    if (entry.app == NULL || entry.name == NULL) {
        free(entry.app);
        free(entry.name);
        forget_value(copy, length);
        return false;
    }
    g_memory[g_memory_count++] = entry;
    return true;
}

/* Returns 1 with a copy of the value, 0 when the name has none, or -1 when memory runs out. */
static int memory_read(const char *app, const char *name, unsigned char **value, size_t *length) {
    size_t index = memory_find(app, name);
    if (index == g_memory_count) return 0;
    const MemorySecret *entry = &g_memory[index];
    unsigned char *copy = malloc(entry->length + 1);
    if (copy == NULL) return -1;
    memcpy(copy, entry->value, entry->length + 1);
    *value = copy;
    *length = entry->length;
    return 1;
}

static bool memory_remove(const char *app, const char *name) {
    size_t index = memory_find(app, name);
    if (index == g_memory_count) return true;
    MemorySecret *entry = &g_memory[index];
    forget_value(entry->value, entry->length);
    free(entry->app);
    free(entry->name);
    g_memory[index] = g_memory[--g_memory_count];
    return true;
}

/* The value that kui_secret_read returned. kui_secret_byte reads it until the next read or clear. */
static unsigned char *g_read;
static size_t g_read_length;

static void release_read(void) {
    if (g_read != NULL) forget_value(g_read, g_read_length);
    g_read = NULL;
    g_read_length = 0;
}

bool kui_secret_write(const char *app, const char *name, const char *value) {
    char fallback[256];
    const char *id = identifier_of(app, fallback, sizeof(fallback));
    if (id == NULL || name == NULL || name[0] == '\0' || value == NULL) return false;
    size_t length = strlen(value);
    if (kui_isolated()) return memory_write(id, name, (const unsigned char *)value, length);
    return kui_platform_secret_write(id, name, (const unsigned char *)value, length);
}

/* Keeps what a store found: 1 for a value, 0 for none and less for a store that did not answer. */
static int keep_read(int found, unsigned char *value, size_t length) {
    if (found == 0) return -1;
    if (found < 0) return -2;
    if (length > INT_MAX) {
        forget_value(value, length);
        return -2;
    }
    g_read = value;
    g_read_length = length;
    return (int)length;
}

int kui_secret_read(const char *app, const char *name) {
    release_read();
    char fallback[256];
    const char *id = identifier_of(app, fallback, sizeof(fallback));
    if (id == NULL || name == NULL || name[0] == '\0') return -2;
    unsigned char *value = NULL;
    size_t length = 0;
    int found = kui_isolated() ? memory_read(id, name, &value, &length)
                           : kui_platform_secret_read(id, name, &value, &length);
    return keep_read(found, value, length);
}

int kui_earlier_secret(const char *service, const char *account) {
    release_read();
#if defined(__APPLE__)
    unsigned char *value = NULL;
    size_t length = 0;
    if (service == NULL || account == NULL || service[0] == '\0' || kui_isolated()) return -1;
    int found = kui_platform_earlier_secret(service, account, &value, &length);
    return keep_read(found, value, length);
#else
    (void)service;
    (void)account;
    return -1;
#endif
}

int kui_earlier_preference(const char *key) {
    release_read();
#if defined(__APPLE__)
    unsigned char *value = NULL;
    size_t length = 0;
    if (key == NULL || key[0] == '\0' || kui_isolated()) return -1;
    int found = kui_platform_earlier_preference(key, &value, &length);
    return keep_read(found, value, length);
#else
    (void)key;
    return -1;
#endif
}

int kui_secret_byte(int index) {
    return index >= 0 && (size_t)index < g_read_length ? g_read[index] : 0;
}

void kui_secret_clear(void) {
    release_read();
}

bool kui_secret_remove(const char *app, const char *name) {
    char fallback[256];
    const char *id = identifier_of(app, fallback, sizeof(fallback));
    if (id == NULL || name == NULL || name[0] == '\0') return false;
    return kui_isolated() ? memory_remove(id, name) : kui_platform_secret_remove(id, name);
}
