/* Secure storage on Windows. DPAPI encrypts each value for the current user, and the encrypted bytes sit
 * in a file in the app's own data folder. DPAPI mixes the app and the name into its key, so a file copied
 * under another name does not decrypt. A value is written to a temporary file and renamed over the old one,
 * so a crash keeps the old value. */
#include "../internal.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* The optional entropy: a tag, then the app and the name. Neither name holds a NUL, so the NUL separators
 * keep the two apart. */
static unsigned char *entropy_for(const char *app, const char *name, size_t *length) {
    static const char tag[] = "kui.secret";
    size_t app_size = strlen(app) + 1, name_size = strlen(name) + 1;
    size_t size = sizeof(tag) + app_size + name_size;
    unsigned char *out = malloc(size);
    if (out == NULL) return NULL;
    memcpy(out, tag, sizeof(tag));
    memcpy(out + sizeof(tag), app, app_size);
    memcpy(out + sizeof(tag) + app_size, name, name_size);
    *length = size;
    return out;
}

/* The file that holds a name's value, and the temporary file it is written through. Both sit in the app's
 * folder. The "v-" prefix keeps every file name clear of Windows device names. A very long name can exceed
 * the path limit; then the store refuses it. The caller frees both with SDL_free. */
static bool locate(const char *app, const char *name, char **value_path, char **temp_path) {
    *value_path = NULL;
    *temp_path = NULL;
    char *encoded_app = kui_secret_encode(app);
    char *encoded_name = encoded_app != NULL ? kui_secret_encode(name) : NULL;
    char *folder_name = NULL, *folder = NULL;
    bool ok = false;
    /* The prefix keeps reserved Windows names such as CON out of the folder name. */
    if (encoded_name != NULL && SDL_asprintf(&folder_name, "secrets-%s", encoded_app) >= 0) {
        folder = SDL_GetPrefPath("KestrelUI", folder_name);
        if (folder != NULL) {
            ok = SDL_asprintf(value_path, "%sv-%s.bin", folder, encoded_name) >= 0 &&
                 SDL_asprintf(temp_path, "%sv-%s.tmp", folder, encoded_name) >= 0;
        }
    }
    SDL_free(folder);
    SDL_free(folder_name);
    free(encoded_app);
    free(encoded_name);
    if (!ok) {
        SDL_free(*value_path);
        SDL_free(*temp_path);
        *value_path = NULL;
        *temp_path = NULL;
    }
    return ok;
}

static bool write_file(const char *path, const unsigned char *bytes, size_t length) {
    SDL_IOStream *file = SDL_IOFromFile(path, "wb");
    if (file == NULL) return false;
    bool written = SDL_WriteIO(file, bytes, length) == length;
    return SDL_CloseIO(file) && written;
}

/* Reads a whole file that is never empty. The caller frees the result. */
static unsigned char *read_file(const char *path, size_t *length) {
    SDL_IOStream *file = SDL_IOFromFile(path, "rb");
    if (file == NULL) return NULL;
    Sint64 size = SDL_GetIOSize(file);
    unsigned char *bytes = NULL;
    if (size > 0 && (uint64_t)size < SIZE_MAX) {
        bytes = malloc((size_t)size);
        if (bytes != NULL && SDL_ReadIO(file, bytes, (size_t)size) != (size_t)size) {
            free(bytes);
            bytes = NULL;
        }
    }
    SDL_CloseIO(file);
    if (bytes != NULL) *length = (size_t)size;
    return bytes;
}

bool kui_platform_secret_write(const char *app, const char *name, const unsigned char *value, size_t length) {
    if (length > MAXDWORD) return false;
    char *value_path = NULL, *temp_path = NULL;
    if (!locate(app, name, &value_path, &temp_path)) return false;
    size_t extra_length = 0;
    unsigned char *extra = entropy_for(app, name, &extra_length);
    bool ok = false;
    if (extra != NULL) {
        DATA_BLOB clear = {(DWORD)length, (BYTE *)value};
        DATA_BLOB salt = {(DWORD)extra_length, extra};
        DATA_BLOB sealed = {0, NULL};
        if (CryptProtectData(&clear, NULL, &salt, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &sealed)) {
            ok = write_file(temp_path, sealed.pbData, sealed.cbData) && SDL_RenamePath(temp_path, value_path);
            if (!ok) SDL_RemovePath(temp_path);
            LocalFree(sealed.pbData);
        }
        free(extra);
    }
    SDL_free(value_path);
    SDL_free(temp_path);
    return ok;
}

int kui_platform_secret_read(const char *app, const char *name, unsigned char **value, size_t *length) {
    char *value_path = NULL, *temp_path = NULL;
    if (!locate(app, name, &value_path, &temp_path)) return -1;
    int result = -1;
    size_t sealed_length = 0;
    unsigned char *sealed = read_file(value_path, &sealed_length);
    if (sealed == NULL) {
        /* Only a file that is absent means no value. One that exists but cannot be read means the store refuses. */
        result = SDL_GetPathInfo(value_path, NULL) ? -1 : 0;
    } else {
        size_t extra_length = 0;
        unsigned char *extra = entropy_for(app, name, &extra_length);
        if (sealed != NULL && extra != NULL) {
            DATA_BLOB in = {(DWORD)sealed_length, sealed};
            DATA_BLOB salt = {(DWORD)extra_length, extra};
            DATA_BLOB out = {0, NULL};
            if (CryptUnprotectData(&in, NULL, &salt, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
                unsigned char *copy = malloc((size_t)out.cbData + 1);
                if (copy != NULL) {
                    if (out.cbData > 0) memcpy(copy, out.pbData, out.cbData);
                    copy[out.cbData] = 0;
                    *value = copy;
                    *length = out.cbData;
                    result = 1;
                }
                kui_secret_wipe(out.pbData, out.cbData);
                LocalFree(out.pbData);
            }
        }
        free(sealed);
        free(extra);
    }
    SDL_free(value_path);
    SDL_free(temp_path);
    return result;
}

bool kui_platform_secret_remove(const char *app, const char *name) {
    char *value_path = NULL, *temp_path = NULL;
    if (!locate(app, name, &value_path, &temp_path)) return false;
    /* A value whose file is already gone counts as removed. A crash may also leave the temporary file. */
    bool removed = SDL_RemovePath(value_path) || !SDL_GetPathInfo(value_path, NULL);
    SDL_RemovePath(temp_path);
    SDL_free(value_path);
    SDL_free(temp_path);
    return removed;
}
