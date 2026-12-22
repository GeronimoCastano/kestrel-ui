/* Secure storage on Linux and the BSDs, through the Secret Service that GNOME Keyring, KWallet and others
 * provide. libsecret is opened at run time, so no app gains a dependency. Without the library, or without a
 * running Secret Service, the store is unavailable, and the value is never written to a file instead. */
#include "../internal.h"

#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

typedef struct _GError GError;

/* The start of libsecret's SecretSchema. The fields after the attributes are reserved and stay zero. */
typedef struct {
    const char *name;
    int flags;
    struct {
        const char *name;
        int type; /* SECRET_SCHEMA_ATTRIBUTE_STRING, which is zero */
    } attributes[32];
    int reserved;
    void *reserved_pointers[7];
} SecretSchemaLayout;

/* The variadic functions take attribute names and values in pairs, ended by a NULL. */
typedef int (*store_fn)(const SecretSchemaLayout *schema, const char *collection, const char *label,
                        const char *password, void *cancellable, GError **error, ...);
typedef char *(*lookup_fn)(const SecretSchemaLayout *schema, void *cancellable, GError **error, ...);
typedef int (*clear_fn)(const SecretSchemaLayout *schema, void *cancellable, GError **error, ...);
typedef void (*free_password_fn)(char *password);
typedef void (*error_free_fn)(GError *error);

static struct {
    bool tried;
    bool ready;
    store_fn store;
    lookup_fn lookup;
    clear_fn clear;
    free_password_fn free_password;
    error_free_fn error_free;
} g_service;

/* Opens libsecret the first time a value is needed. A failed open is kept, so the store is not retried on
 * every call. */
static bool service(void) {
    if (g_service.tried) return g_service.ready;
    g_service.tried = true;
    void *secret = dlopen("libsecret-1.so.0", RTLD_NOW | RTLD_LOCAL);
    void *glib = dlopen("libglib-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
    if (secret == NULL || glib == NULL) return false;
    g_service.store = (store_fn)dlsym(secret, "secret_password_store_sync");
    g_service.lookup = (lookup_fn)dlsym(secret, "secret_password_lookup_sync");
    g_service.clear = (clear_fn)dlsym(secret, "secret_password_clear_sync");
    g_service.free_password = (free_password_fn)dlsym(secret, "secret_password_free");
    g_service.error_free = (error_free_fn)dlsym(glib, "g_error_free");
    g_service.ready = g_service.store != NULL && g_service.lookup != NULL && g_service.clear != NULL &&
                      g_service.free_password != NULL && g_service.error_free != NULL;
    return g_service.ready;
}

/* Items are found by their app and name attributes. The Secret Service compares them exactly, and the
 * values are already encoded, so no two names share an item. */
static const SecretSchemaLayout schema = {
    .name = "org.kestrel.ui.secret",
    .attributes = {{.name = "app"}, {.name = "name"}},
};

static void wipe_and_free_password(char *password) {
    if (password == NULL) return;
    kui_secret_wipe(password, strlen(password));
    g_service.free_password(password);
}

bool kui_platform_secret_write(const char *app, const char *name, const unsigned char *value, size_t length) {
    if (!service()) return false;
    char *encoded_app = kui_secret_encode(app);
    char *encoded_name = encoded_app != NULL ? kui_secret_encode(name) : NULL;
    char *password = encoded_name != NULL ? malloc(length + 1) : NULL;
    bool ok = false;
    if (password != NULL) {
        memcpy(password, value, length);
        password[length] = 0;
        GError *error = NULL;
        ok = g_service.store(&schema, NULL, app, password, NULL, &error,
                             "app", encoded_app, "name", encoded_name, (const char *)NULL) != 0;
        if (error != NULL) {
            g_service.error_free(error);
            ok = false;
        }
        kui_secret_wipe(password, length + 1);
        free(password);
    }
    free(encoded_app);
    free(encoded_name);
    return ok;
}

int kui_platform_secret_read(const char *app, const char *name, unsigned char **value, size_t *length) {
    if (!service()) return -1;
    char *encoded_app = kui_secret_encode(app);
    char *encoded_name = encoded_app != NULL ? kui_secret_encode(name) : NULL;
    int result = -1;
    if (encoded_name != NULL) {
        GError *error = NULL;
        char *password = g_service.lookup(&schema, NULL, &error, "app", encoded_app, "name", encoded_name,
                                          (const char *)NULL);
        if (error != NULL) {
            g_service.error_free(error);
            wipe_and_free_password(password);
        } else if (password == NULL) {
            result = 0;
        } else {
            size_t size = strlen(password);
            unsigned char *copy = malloc(size + 1);
            if (copy != NULL) {
                memcpy(copy, password, size + 1);
                *value = copy;
                *length = size;
                result = 1;
            }
            wipe_and_free_password(password);
        }
    }
    free(encoded_app);
    free(encoded_name);
    return result;
}

bool kui_platform_secret_remove(const char *app, const char *name) {
    if (!service()) return false;
    char *encoded_app = kui_secret_encode(app);
    char *encoded_name = encoded_app != NULL ? kui_secret_encode(name) : NULL;
    bool ok = false;
    if (encoded_name != NULL) {
        /* The return value says whether an item was removed. An error means the service refused, and no
         * item at all is a success, so only the error matters here. */
        GError *error = NULL;
        g_service.clear(&schema, NULL, &error, "app", encoded_app, "name", encoded_name, (const char *)NULL);
        ok = error == NULL;
        if (error != NULL) g_service.error_free(error);
    }
    free(encoded_app);
    free(encoded_name);
    return ok;
}
