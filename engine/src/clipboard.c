/* Pictures on the clipboard, as PNG between apps. */
#include "internal.h"
#include "kui/kui.h"

#include <stdlib.h>
#include <string.h>

/* What this app copied last. Other apps ask for it when somebody pastes. */
typedef struct {
    unsigned char *pixels; /* straight RGBA, until the first paste needs a PNG */
    int width, height;
    void *png;
    size_t size;
} Copied;

static Copied g_kept; /* the clipboard of headless apps */

static bool is_png(const void *data, size_t size) { return size > 8 && memcmp(data, "\x89PNG\r\n\x1a\n", 8) == 0; }

static void *encode(const unsigned char *pixels, int width, int height, size_t *size) {
    SDL_Surface *surface = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, (void *)pixels, width * 4);
    SDL_IOStream *memory = SDL_IOFromDynamicMem();
    void *png = NULL;
    if (surface != NULL && memory != NULL && SDL_SavePNG_IO(surface, memory, false)) {
        Sint64 length = SDL_GetIOSize(memory);
        png = length > 0 ? SDL_malloc((size_t)length) : NULL;
        if (png != NULL && SDL_SeekIO(memory, 0, SDL_IO_SEEK_SET) == 0)
            *size = SDL_ReadIO(memory, png, (size_t)length);
    }
    if (memory != NULL) SDL_CloseIO(memory);
    SDL_DestroySurface(surface);
    return png;
}

static const void *png_of(Copied *copied, size_t *size) {
    if (copied->png == NULL && copied->pixels != NULL)
        copied->png = encode(copied->pixels, copied->width, copied->height, &copied->size);
    *size = copied->png != NULL ? copied->size : 0;
    return copied->png;
}

static void forget(Copied *copied) {
    free(copied->pixels);
    SDL_free(copied->png);
    *copied = (Copied){0};
}

static bool load(const char *path, Copied *copied) {
    size_t size = 0;
    void *file = SDL_LoadFile(path, &size);
    if (file != NULL && is_png(file, size) && kui_picture_size(path, &copied->width, &copied->height)) {
        copied->png = file;
        copied->size = size;
        return true;
    }
    SDL_free(file);
    copied->pixels = kui_image_pixels(path, &copied->width, &copied->height);
    return copied->pixels != NULL;
}

static bool save(const char *path, const void *data, size_t size) {
    if (is_png(data, size)) return SDL_SaveFile(path, data, size);
    int width, height;
    unsigned char *pixels = data != NULL ? kui_picture_decode(data, size, 0, &width, &height) : NULL;
    size_t length = 0;
    void *png = pixels != NULL ? encode(pixels, width, height, &length) : NULL;
    bool saved = png != NULL && SDL_SaveFile(path, png, length);
    SDL_free(png);
    free(pixels);
    return saved;
}

#if defined(SDL_PLATFORM_WIN32)
static bool copy(KuiAppRec *app, const char *path) {
    Copied copied = {0};
    if (!load(path, &copied)) return false;
    if (copied.pixels == NULL) copied.pixels = kui_image_pixels(path, &copied.width, &copied.height);
    bool done = copied.pixels != NULL &&
                kui_system_copy_image(app, copied.pixels, copied.width, copied.height, copied.png, copied.size);
    forget(&copied);
    return done;
}
#elif defined(__APPLE__) || defined(SDL_PLATFORM_ANDROID)
static bool copy(KuiAppRec *app, const char *path) { return kui_system_copy_image(app, path); }
#else
static const void *SDLCALL give(void *data, const char *type, size_t *size) {
    (void)type;
    return png_of(data, size);
}

static void SDLCALL replaced(void *data) {
    forget(data);
    SDL_free(data);
}

static bool copy(KuiAppRec *app, const char *path) {
    (void)app;
    static const char *types[] = {"image/png"};
    Copied *copied = SDL_calloc(1, sizeof(*copied));
    if (copied == NULL || !load(path, copied)) {
        SDL_free(copied);
        return false;
    }
    return SDL_SetClipboardData(give, replaced, copied, types, 1);
}
#endif

/* A headless app keeps a clipboard of its own, so a test never replaces what a person copied. */
static char *g_kept_text;
bool kui_clipboard_apart;

bool kui_clipboard_put(const KuiAppRec *app, const char *text) {
    if (!app->headless) return SDL_SetClipboardText(text);
    SDL_free(g_kept_text);
    g_kept_text = SDL_strdup(text);
    return g_kept_text != NULL;
}

/* The caller frees it with SDL_free. */
char *kui_clipboard_take(const KuiAppRec *app) {
    return app->headless ? SDL_strdup(g_kept_text != NULL ? g_kept_text : "") : SDL_GetClipboardText();
}

bool kui_clipboard_holds_text(const KuiAppRec *app) {
    return app->headless ? g_kept_text != NULL && g_kept_text[0] != '\0' : SDL_HasClipboardText();
}

bool kui_clipboard_set_image(KuiApp handle, const char *path) {
    KuiAppRec *app = kui_internal_app(handle);
    const char *file = app != NULL ? kui_image_file(path) : NULL;
    if (file == NULL) return false;
    if (!app->headless) return copy(app, file);
    Copied copied = {0};
    if (!load(file, &copied)) return false;
    forget(&g_kept);
    g_kept = copied;
    return true;
}

bool kui_clipboard_get_image(KuiApp handle, const char *path) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || path == NULL || path[0] == '\0') return false;
    size_t size = 0;
    if (app->headless) {
        const void *png = png_of(&g_kept, &size);
        return png != NULL && SDL_SaveFile(path, png, size);
    }
#if defined(__APPLE__) || defined(SDL_PLATFORM_ANDROID)
    return kui_system_paste_image(app, path);
#else
    static const char *types[] = {"image/png", "image/bmp", "image/jpeg"};
    for (int i = 0; i < 3; i++) {
        if (!SDL_HasClipboardData(types[i])) continue;
        void *data = SDL_GetClipboardData(types[i], &size);
        bool saved = data != NULL && save(path, data, size);
        SDL_free(data);
        if (saved) return true;
    }
    return false;
#endif
}

#if defined(__APPLE__) || defined(SDL_PLATFORM_ANDROID)
/* What the system's own clipboard held, in any format that the engine reads. */
bool kui_clipboard_save(const char *path, const void *data, size_t size) { return save(path, data, size); }
#endif
