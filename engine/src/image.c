#include "internal.h"
#include "base64.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#include <string.h>
#define access _access
#define strcasecmp _stricmp
#ifndef R_OK
#define R_OK 4
#endif
#else
#include <unistd.h>
#endif

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wunused-function"
#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"
#pragma clang diagnostic pop
#include "svg_parts.h"

typedef struct KuiImageEntry {
    char path[512];
    int width;
    int height;
    int target_width;
    int target_height;
    bool themed; /* drawn in the light theme's colours */
    SDL_GPUTexture *texture;
    Uint64 retry_at; /* a failed decode is tried again after this tick */
    unsigned long long last_used; /* last frame that drew it, for the LRU cap */
} KuiImageEntry;

/* The software path has no GPU device: the cache keeps CPU pixels where it would keep a texture
 * (see KuiSoftImage). These two make and free either kind. */
static bool soft_images(const KuiAppRec *app) { return app->gpu == NULL && app->software; }

static SDL_GPUTexture *soft_image(const unsigned char *pixels, int w, int h) {
    KuiSoftImage *image = malloc(sizeof(*image));
    unsigned char *copy = malloc((size_t)w * (size_t)h * 4);
    if (image == NULL || copy == NULL) {
        free(image);
        free(copy);
        return NULL;
    }
    if (pixels != NULL) memcpy(copy, pixels, (size_t)w * (size_t)h * 4);
    *image = (KuiSoftImage){w, h, copy};
    return (SDL_GPUTexture *)image;
}

static void release_texture(KuiAppRec *app, SDL_GPUTexture *texture) {
    if (texture == NULL) return;
    if (soft_images(app)) {
        free(((KuiSoftImage *)texture)->rgba);
        free(texture);
    } else if (app->gpu != NULL) {
        SDL_ReleaseGPUTexture(app->gpu, texture);
    }
}

/* A failed decode is tried again after this many milliseconds: a file that
 * appears later still shows, and a missing one is not read on every frame. */
#define KUI_IMAGE_RETRY_MS 1000

typedef struct KuiIntrinsicEntry {
    char path[512];
    double width;
    double height;
    bool ok;
    Uint64 retry_at;
} KuiIntrinsicEntry;

/* Natural sizes are read once per path, so an SVG icon is not parsed on every
 * frame just to be laid out. */
static KuiIntrinsicEntry *intrinsics = NULL;
static int intrinsic_count = 0;
static int intrinsic_capacity = 0;

static bool svg_path(const char *path);

static KuiIntrinsicEntry *find_intrinsic(const char *path) {
    for (int i = 0; i < intrinsic_count; i++) {
        if (strcmp(intrinsics[i].path, path) == 0) return &intrinsics[i];
    }
    return NULL;
}

static void forget_intrinsic(const char *path) {
    KuiIntrinsicEntry *entry = find_intrinsic(path);
    if (entry != NULL) *entry = intrinsics[--intrinsic_count];
}

static KuiImageEntry *find_image(KuiAppRec *app, const char *path, int target_width,
                                 int target_height, bool themed) {
    /* Every image - an SVG or a raster cover - is cached at the display size it was drawn
     * for, so a 48 pt row avatar never shares a 640 px photo's texture with a full card. */
    for (int i = 0; i < app->image_count; i++) {
        if (strcmp(app->images[i].path, path) == 0 &&
            app->images[i].target_width == target_width &&
            app->images[i].target_height == target_height && app->images[i].themed == themed) {
            return &app->images[i];
        }
    }
    return NULL;
}

static bool store_image(KuiAppRec *app, const char *path, int width, int height,
                        int target_width, int target_height, bool themed, SDL_GPUTexture *texture) {
    if (app->image_count == app->image_capacity) {
        int capacity = app->image_capacity > 0 ? app->image_capacity * 2 : 32;
        KuiImageEntry *images = realloc(app->images, (size_t)capacity * sizeof(KuiImageEntry));
        if (images == NULL) {
            return false;
        }
        app->images = images;
        app->image_capacity = capacity;
    }
    KuiImageEntry *entry = &app->images[app->image_count++];
    if (texture != NULL) app->image_budget_pending = true;
    SDL_strlcpy(entry->path, path, sizeof(entry->path));
    entry->width = width;
    entry->height = height;
    entry->target_width = target_width;
    entry->target_height = target_height;
    entry->themed = themed;
    entry->texture = texture;
    entry->retry_at = 0;
    entry->last_used = app->frame;
    return true;
}

/* Each (path, display size) texture. Textures not drawn for a while give memory back:
 * the cache is bounded by KUI_IMAGE_BUDGET rather than holding every cover a session saw. */

/* A texture close to the size it shows at needs no smaller levels: they are a third more memory for
 * nothing. One well past it (a decoder that cannot downsample) is drawn through its mip chain. */
static bool needs_mips(int width, int height, int target_width, int target_height) {
    return width > target_width + target_width / 2 && height > target_height + target_height / 2;
}

/* The longest side to decode so that the picture covers a target of this many device pixels on both
 * axes, whatever its shape: a wide photo cropped to a square still fills the square's height. */
static int decode_side(const char *path, int target_width, int target_height) {
    int side = target_width > target_height ? target_width : target_height;
    double w = 0.0, h = 0.0;
    if (kui_image_intrinsic_size(path, &w, &h) && w > 0.0 && h > 0.0) {
        double cover = fmax((double)target_width / w, (double)target_height / h);
        if (cover < 1.0) side = (int)ceil(fmax(w, h) * cover);
        else side = (int)fmax(w, h);
    }
    if (side < 16) side = 16;
    return side > 8192 ? 8192 : side;
}

/* Halves a decoded picture while it stays at least `side` long, weighting colour by alpha. Only
 * Apple's decoder downsamples on its own; elsewhere this keeps a small cover from holding the
 * whole file's pixels. Works in place: each output pixel is written before any later one is read. */
static void halve_to(unsigned char *pixels, int *width, int *height, int side) {
    int w = *width, h = *height;
    while ((w > h ? w : h) / 2 >= side && w > 1 && h > 1) {
        int nw = w / 2, nh = h / 2;
        for (int y = 0; y < nh; y++) {
            for (int x = 0; x < nw; x++) {
                const unsigned char *a = pixels + ((size_t)(2 * y) * (size_t)w + (size_t)(2 * x)) * 4;
                const unsigned char *b = a + (size_t)w * 4;
                unsigned alpha = a[3] + a[7] + b[3] + b[7];
                unsigned char out[4];
                for (int k = 0; k < 3; k++) {
                    unsigned sum = a[k] * a[3] + a[4 + k] * a[7] + b[k] * b[3] + b[4 + k] * b[7];
                    out[k] = alpha > 0 ? (unsigned char)((sum + alpha / 2) / alpha) : 0;
                }
                out[3] = (unsigned char)((alpha + 2) / 4);
                memcpy(pixels + ((size_t)y * (size_t)nw + (size_t)x) * 4, out, 4);
            }
        }
        w = nw;
        h = nh;
    }
    *width = w;
    *height = h;
}

unsigned char *kui_image_decode(const char *asset, int side, int *width, int *height) {
    /* A row avatar or cover thumbnail asks for a display size well below the file's: ask
     * the platform to decode straight to it, or every cover becomes a full-resolution
     * texture with mips. */
    unsigned char *pixels = kui_platform_decode_image_scaled(asset, side, width, height);
    if (pixels != NULL) return pixels;
    pixels = kui_image_pixels(asset, width, height);
    if (pixels != NULL) halve_to(pixels, width, height, side);
    return pixels;
}

/* A picture of this many pixels takes a few milliseconds to decode: longer than a frame can spare. */
#define KUI_IMAGE_LARGE 1500000.0
/* The first frame waits this long for its large pictures, so a window opens with them in place. */
#define KUI_IMAGE_FIRST_NS (40 * SDL_NS_PER_MS)

static bool loads_in_background(KuiAppRec *app, const char *path) {
    double w = 0.0, h = 0.0;
    if (app->pdf != NULL || !kui_image_intrinsic_size(path, &w, &h) || w * h < KUI_IMAGE_LARGE) return false;
    /* A headless run shows the same frames each time, so its pictures are there at once. */
    if (app->headless) return getenv("KUI_IMAGE_BACKGROUND") != NULL;
    return app->frame > 1 || app->image_waited >= KUI_IMAGE_FIRST_NS;
}

/* The same picture at another size, for the time until the right one is there. */
static KuiImageEntry *stand_in(KuiAppRec *app, const char *path) {
    KuiImageEntry *best = NULL;
    for (int i = 0; i < app->image_count; i++) {
        KuiImageEntry *entry = &app->images[i];
        if (entry->texture != NULL && (best == NULL || entry->width > best->width) && strcmp(entry->path, path) == 0) best = entry;
    }
    return best;
}

static size_t image_texture_bytes(const KuiImageEntry *entry) {
    if (entry->texture == NULL) return 0;
    /* A mip chain, where there is one, adds about a third to the base level. */
    size_t bytes = (size_t)entry->width * (size_t)entry->height * 4u;
    return needs_mips(entry->width, entry->height, entry->target_width, entry->target_height) ? bytes + bytes / 3u : bytes;
}

/* Lets go of the pictures unused for longest until the rest fit in `budget`; those of the frame
 * being drawn always stay. A screen can need more than the budget by itself, and then a picture that
 * skips one frame, or alternates between two sizes, would be drawn again each time it returns. So a
 * budget that is not zero also spares KUI_IMAGE_RECENT bytes of what the last second showed. */
void kui_image_trim(KuiAppRec *app, size_t budget) {
    size_t total = 0, shown = 0;
    for (int i = 0; i < app->image_count; i++) {
        size_t bytes = image_texture_bytes(&app->images[i]);
        total += bytes;
        if (app->images[i].last_used >= app->frame) shown += bytes;
    }
    size_t spared = budget == 0 ? 0 : (shown > budget ? shown : budget) + KUI_IMAGE_RECENT;
    while (total > budget) {
        int oldest = -1;
        unsigned long long oldest_used = 0;
        for (int i = 0; i < app->image_count; i++) {
            KuiImageEntry *entry = &app->images[i];
            if (entry->texture == NULL || entry->last_used >= app->frame) continue;
            if (oldest < 0 || entry->last_used < oldest_used) { oldest = i; oldest_used = entry->last_used; }
        }
        if (oldest < 0) break;
        if (total <= spared && oldest_used + 60 >= app->frame) break;
        total -= image_texture_bytes(&app->images[oldest]);
        release_texture(app, app->images[oldest].texture);
        app->images[oldest] = app->images[app->image_count - 1];
        app->image_count--;
    }
    app->image_budget_pending = total > KUI_IMAGE_BUDGET;
}

void kui_image_invalidate(KuiAppRec *app, const char *path) {
    if (path == NULL) return;
    forget_intrinsic(path);
    if (app == NULL) return;
    kui_image_loader_drop(app, path);
    for (int i = app->image_count - 1; i >= 0; i--) {
        if (strcmp(app->images[i].path, path) != 0) continue;
        release_texture(app, app->images[i].texture);
        app->images[i] = app->images[app->image_count - 1];
        app->image_count--;
    }
}

/* A relative asset path resolves against, in order: the working directory, the
 * app bundle's Resources folder, the executable's folder, then up to three of
 * its parent folders. The parents let a binary built in build/ find the assets
 * of the repository it came from, whatever directory it is started from. */
#ifdef SDL_PLATFORM_ANDROID
#include <sys/stat.h>
/* An APK's assets are not files: nanosvg cannot open them. The first use of an
 * assets/ path copies it from the package into the app's cache directory, once per size, and the
 * loaders read that copy. */
static const char *android_asset_copy(const char *path) {
    static char buffer[1024];
    if (strncmp(path, "assets/", 7) != 0) return NULL;
    const char *cache = SDL_GetAndroidCachePath();
    if (cache == NULL) return NULL;
    SDL_IOStream *io = SDL_IOFromFile(path + 7, "rb");
    if (io == NULL) return NULL;
    Sint64 size = SDL_GetIOSize(io);
    snprintf(buffer, sizeof(buffer), "%s/%s", cache, path);
    struct stat info;
    if (stat(buffer, &info) == 0 && size >= 0 && info.st_size == size) {
        SDL_CloseIO(io);
        return buffer;
    }
    for (char *slash = buffer + strlen(cache) + 1; (slash = strchr(slash, '/')) != NULL; slash++) {
        *slash = '\0';
        mkdir(buffer, 0700);
        *slash = '/';
    }
    size_t length = 0;
    void *data = SDL_LoadFile_IO(io, &length, true);
    if (data == NULL) return NULL;
    bool written = SDL_SaveFile(buffer, data, length);
    SDL_free(data);
    return written ? buffer : NULL;
}
#endif

#ifndef KUI_SOURCE_DIR
#define KUI_SOURCE_DIR "."
#endif
#ifndef KUI_INSTALL_DIR
#define KUI_INSTALL_DIR "."
#endif

static const char *resolved_asset(const char *path) {
    static char buffer[1024];
    static const char *const roots[] = {"../Resources/", "", "../", "../../", "../../../"};
    if (path == NULL || path[0] == '\0') return path;
    if (kui_web_address(path)) {
        const char *file = kui_remote_ready(path);
        return file != NULL ? file : path;
    }
    if (access(path, R_OK) == 0) return path;
#ifdef SDL_PLATFORM_ANDROID
    const char *copy = android_asset_copy(path);
    if (copy != NULL) return copy;
#endif
    const char *base = SDL_GetBasePath();
    if (base != NULL) {
        for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
            snprintf(buffer, sizeof(buffer), "%s%s%s", base, roots[i], path);
            if (access(buffer, R_OK) == 0) return buffer;
        }
    }
    /* kui's own assets, such as the icons of svgIcon, from the source folder or the install. */
    if (strncmp(path, "assets/", 7) == 0) {
        snprintf(buffer, sizeof(buffer), "%s/%s", KUI_SOURCE_DIR, path);
        if (access(buffer, R_OK) == 0) return buffer;
        snprintf(buffer, sizeof(buffer), "%s/%s", KUI_INSTALL_DIR, path);
        if (access(buffer, R_OK) == 0) return buffer;
    }
    return path;
}

static bool svg_path(const char *path) {
    size_t length = strlen(path);
    return length >= 4 && strcasecmp(path + length - 4, ".svg") == 0;
}

/* The symbol that "symbol:<points>:<weight>:<name>" asks for, or NULL for any other path. */
static const char *system_symbol(const char *path) {
    return strncmp(path, "symbol:", 7) == 0 ? path + 7 : NULL;
}

bool kui_image_is_symbol(const char *path) { return system_symbol(path) != NULL; }

bool kui_image_vector(const char *path) { return svg_path(path) || system_symbol(path) != NULL; }

/* Reads the natural size of an image file into the cache. Passing an existing
 * entry re-reads it in place; passing NULL adds one. */
static KuiIntrinsicEntry *probe_intrinsic(const char *path, KuiIntrinsicEntry *entry) {
    if (entry == NULL) {
        if (intrinsic_count == intrinsic_capacity) {
            int capacity = intrinsic_capacity > 0 ? intrinsic_capacity * 2 : 64;
            KuiIntrinsicEntry *grown = realloc(intrinsics, (size_t)capacity * sizeof(KuiIntrinsicEntry));
            if (grown == NULL) return NULL;
            intrinsics = grown;
            intrinsic_capacity = capacity;
        }
        entry = &intrinsics[intrinsic_count++];
        SDL_strlcpy(entry->path, path, sizeof(entry->path));
    }
    entry->width = 0.0;
    entry->height = 0.0;
    entry->ok = false;
    const char *symbol = system_symbol(path);
    const char *asset = symbol == NULL ? resolved_asset(path) : path;
    if (symbol != NULL) {
        entry->ok = kui_platform_symbol_size(symbol, &entry->width, &entry->height);
    } else if (svg_path(asset)) {
        NSVGimage *svg = nsvgParseFromFile(asset, "px", 96.0f);
        if (svg != NULL) {
            entry->ok = svg->width > 0.0f && svg->height > 0.0f;
            if (entry->ok) {
                entry->width = svg->width;
                entry->height = svg->height;
            }
            nsvgDelete(svg);
        }
    } else {
        int w = 0, h = 0;
        if (kui_picture_size(asset, &w, &h) || kui_platform_image_size(asset, &w, &h)) {
            entry->ok = true;
            entry->width = w;
            entry->height = h;
        }
    }
    entry->retry_at = entry->ok ? 0 : SDL_GetTicks() + KUI_IMAGE_RETRY_MS;
    return entry;
}

bool kui_image_intrinsic_size(const char *path, double *width, double *height) {
    if (path == NULL || path[0] == '\0' || width == NULL || height == NULL) return false;
    KuiIntrinsicEntry *entry = find_intrinsic(path);
    if (entry == NULL || (!entry->ok && SDL_GetTicks() >= entry->retry_at)) {
        entry = probe_intrinsic(path, entry);
    }
    if (entry == NULL || !entry->ok) return false;
    *width = entry->width;
    *height = entry->height;
    return true;
}


/* A parsed SVG, kept for the app's lifetime. The parser is the expensive part of drawing an
 * icon; rasterizing the same document at another size is cheap. */
static NSVGimage *svg_parse_cached(KuiAppRec *app, const char *path) {
    for (int i = 0; i < app->svg_cache_count; i++) {
        if (strcmp(app->svg_cache[i].path, path) == 0) return (NSVGimage *)app->svg_cache[i].image;
    }
    NSVGimage *svg = svg_parse_file(app, path);
    if (svg == NULL) return NULL;
    int capacity = (int)(sizeof(app->svg_cache) / sizeof(app->svg_cache[0]));
    int slot = app->svg_cache_count < capacity ? app->svg_cache_count++
                                              : app->svg_cache_next++ % capacity;
    KuiSvgEntry *entry = &app->svg_cache[slot];
    if (entry->image != NULL) nsvgDelete((NSVGimage *)entry->image);
    SDL_strlcpy(entry->path, path, sizeof(entry->path));
    entry->image = svg;
    return svg;
}

/* The scale at which a picture fills the target, or its own size up to 512 pixels, and the pixels that
 * takes. No side passes 2048, whatever size the file claims. 0 when it has no size. */
static double svg_fit(const NSVGimage *svg, int target_width, int target_height, int *w, int *h) {
    double width = svg->width, height = svg->height, largest = width > height ? width : height;
    if (!(width > 0.0 && height > 0.0) || !isfinite(largest)) return 0.0;
    double scale = largest > 512.0 ? 512.0 / largest : 1.0;
    if (target_width > 0 && target_height > 0) {
        double sx = target_width / width, sy = target_height / height;
        scale = sx > sy ? sx : sy;
    }
    if (largest * scale > 2048.0) scale = 2048.0 / largest;
    *w = (int)(width * scale + 0.5);
    *h = (int)(height * scale + 0.5);
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
    return scale;
}

static unsigned char *svg_pixels(KuiAppRec *app, const char *path, int target_width, int target_height,
                                 int *width, int *height) {
    NSVGimage *svg = svg_parse_cached(app, path);
    if (svg == NULL) return NULL;
    int w = 0, h = 0;
    double scale = svg_fit(svg, target_width, target_height, &w, &h);
    if (scale <= 0.0) return NULL;
    if ((long long)w * h > 1024 * 1024) {
        unsigned char *pixels = calloc((size_t)w * (size_t)h * 4, 1);
        NSVGrasterizer *direct = pixels != NULL ? nsvgCreateRasterizer() : NULL;
        if (direct != NULL) {
            nsvgRasterize(direct, svg, 0.0f, 0.0f, (float)scale, pixels, w, h, w * 4);
            nsvgDeleteRasterizer(direct);
        } else {
            free(pixels);
            pixels = NULL;
        }
        if (pixels != NULL) {
            *width = w;
            *height = h;
        }
        return pixels;
    }
    int sw = w * 2;
    int sh = h * 2;
    unsigned char *source = calloc((size_t)sw * (size_t)sh * 4, 1);
    NSVGrasterizer *rasterizer = source != NULL ? nsvgCreateRasterizer() : NULL;
    if (rasterizer != NULL) {
        nsvgRasterize(rasterizer, svg, 0.0f, 0.0f, (float)(scale * 2.0), source, sw, sh, sw * 4);
        nsvgDeleteRasterizer(rasterizer);
    } else {
        free(source);
        source = NULL;
    }
    unsigned char *pixels = NULL;
    if (source != NULL) {
        pixels = calloc((size_t)w * (size_t)h * 4, 1);
        if (pixels != NULL) {
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++) {
                    unsigned int sum[4] = {0, 0, 0, 0};
                    unsigned int weight = 0;
                    for (int dy = 0; dy < 2; dy++) {
                        for (int dx = 0; dx < 2; dx++) {
                            const unsigned char *p = source + (((size_t)(y * 2 + dy) * sw + x * 2 + dx) * 4);
                            unsigned int alpha = p[3];
                            for (int c = 0; c < 3; c++) sum[c] += (unsigned int)p[c] * alpha;
                            sum[3] += alpha;
                            weight += alpha;
                        }
                    }
                    unsigned char *q = pixels + (((size_t)y * w + x) * 4);
                    if (weight > 0) {
                        for (int c = 0; c < 3; c++) q[c] = (unsigned char)((sum[c] + weight / 2) / weight);
                    }
                    q[3] = (unsigned char)((sum[3] + 2) / 4);
                }
            }
        }
        free(source);
    }
    if (pixels != NULL) {
        *width = w;
        *height = h;
    }
    return pixels;
}

/* An inline SVG document is parsed from a copy of its markup, since the parser rewrites the
 * buffer. The parse happens once per document; every frame after that reuses the tree. */
static bool svg_document_parse(KuiAppRec *app, KuiSvgDocument *document) {
    if (document->image != NULL) return true;
    if (document->markup == NULL) return false;
    size_t length = strlen(document->markup);
    char *copy = malloc(length + 1);
    if (copy == NULL) return false;
    memcpy(copy, document->markup, length + 1);
    NSVGimage *image = svg_parse_parts(app, -1, copy);
    free(copy);
    if (image == NULL || !(image->width > 0.0f) || !(image->height > 0.0f)) {
        if (image != NULL) nsvgDelete(image);
        return false;
    }
    document->image = image;
    document->width = image->width;
    document->height = image->height;
    (void)app;
    return true;
}

/* Dynamic inline SVG (a live dial arc, a waveform cursor, a generated plot) gets a fresh
 * content hash whenever its markup changes. Keep recent documents for reuse, but never let
 * history grow without bound: once the frame moves on, retire the oldest unused documents
 * and their raster textures. Documents used in this frame or the last are never taken away. */
#define KUI_SVG_DOCUMENT_HISTORY 16
static uint64_t inline_svg_hash(const char *key);

static void release_inline_svg_textures(KuiAppRec *app, uint64_t hash) {
    if (app == NULL || hash == 0) return;
    for (int i = app->image_count - 1; i >= 0; i--) {
        if (inline_svg_hash(app->images[i].path) != hash) continue;
        release_texture(app, app->images[i].texture);
        app->images[i] = app->images[app->image_count - 1];
        app->image_count--;
    }
}

KuiSvgDocument *kui_svg_document_find(KuiAppRec *app, uint64_t hash) {
    if (app == NULL || hash == 0) return NULL;
    for (int i = 0; i < app->svg_document_count; i++) {
        if (app->svg_documents[i].hash == hash) {
            app->svg_documents[i].last_frame = app->frame;
            return &app->svg_documents[i];
        }
    }
    return NULL;
}

/* Registers a document, or finds the one already registered with the same content. */
KuiSvgDocument *kui_svg_document_register(KuiAppRec *app, uint64_t hash, const char *markup) {
    if (app == NULL) return NULL;
    KuiSvgDocument *found = kui_svg_document_find(app, hash);
    if (found != NULL) return found;
    while (app->svg_document_count >= KUI_SVG_DOCUMENT_HISTORY) {
        int victim = -1;
        for (int i = 0; i < app->svg_document_count; i++) {
            KuiSvgDocument *candidate = &app->svg_documents[i];
            /* The tree is still being built, so a document the last frame showed may be the next
             * one asked for. Only older history goes; a wide screen grows the list instead. */
            if (candidate->last_frame + 1 >= app->frame) continue;
            if (victim < 0 || candidate->last_frame < app->svg_documents[victim].last_frame) victim = i;
        }
        if (victim < 0) break;
        KuiSvgDocument *old = &app->svg_documents[victim];
        release_inline_svg_textures(app, old->hash);
        if (old->image != NULL) nsvgDelete((NSVGimage *)old->image);
        free(old->markup);
        int last = app->svg_document_count - 1;
        if (victim != last) app->svg_documents[victim] = app->svg_documents[last];
        app->svg_document_count--;
    }
    if (app->svg_document_count == app->svg_document_capacity) {
        int capacity = app->svg_document_capacity > 0 ? app->svg_document_capacity * 2 : 16;
        KuiSvgDocument *grown = realloc(app->svg_documents, (size_t)capacity * sizeof(KuiSvgDocument));
        if (grown == NULL) return NULL;
        app->svg_documents = grown;
        app->svg_document_capacity = capacity;
    }
    KuiSvgDocument *document = &app->svg_documents[app->svg_document_count];
    memset(document, 0, sizeof(*document));
    document->markup = strdup(markup);
    if (document->markup == NULL) return NULL;
    document->hash = hash;
    document->last_frame = app->frame;
    app->svg_document_count++;
    return document;
}

/* The hash an inline SVG key carries, or 0 for a file path. */
static uint64_t inline_svg_hash(const char *key) {
    static const char prefix[] = "inline-svg:";
    if (key == NULL || strncmp(key, prefix, sizeof(prefix) - 1) != 0) return 0;
    uint64_t hash = 0;
    const char *text = key + sizeof(prefix) - 1;
    for (; *text != '\0' && *text != '#'; text++) {
        int digit = *text >= '0' && *text <= '9' ? *text - '0'
                  : *text >= 'a' && *text <= 'f' ? *text - 'a' + 10
                  : *text >= 'A' && *text <= 'F' ? *text - 'A' + 10 : -1;
        if (digit < 0) return 0;
        hash = hash * 16u + (uint64_t)digit;
    }
    return hash;
}

/* SVGs exported as an image filling the viewBox have no vector shapes.
 * Keep the original RGBA pixels for the normal texture sampler. Never load a URL. */
static unsigned char *svg_embedded_png(const char *markup, int *width, int *height) {
    const char *tag = strstr(markup, "<image");
    if (!tag || strstr(tag + 6, "<image")) return NULL;
    const char *end = strchr(tag, '>');
    const char *data = strstr(tag, "data:image/png;base64,");
    if (!end || !data || data >= end || (data[-1] != '"' && data[-1] != 39)) return NULL;
    char quote = data[-1];
    data += strlen("data:image/png;base64,");
    const char *stop = strchr(data, quote);
    if (!stop || stop > end || stop - data > 16 * 1024 * 1024) return NULL;
    unsigned char *bytes = NULL;
    size_t length = 0;
    if (!base64_decode((const unsigned char *)data, (size_t)(stop - data), &bytes, &length)) return NULL;
    unsigned char *rgba = kui_picture_decode(bytes, length, 4096, width, height);
    free(bytes);
    return rgba;
}

/* Rasterizes an already parsed document at the size the node draws it, same rules as a file. */
/* A raster key's dash override, "#d<count>,<a>,<b>,<c>,<d>,<offset>". */
typedef struct SvgDash { int count; float values[4]; float offset; } SvgDash;
/* Raster variants kept per drawing for dash overrides: the resting states and a short trail. */
#define KUI_DASH_VARIANTS 6

static bool parse_dash(const char *path, SvgDash *dash) {
    const char *at = path != NULL ? strstr(path, "#d") : NULL;
    if (at == NULL) return false;
    float v[6] = {0};
    if (sscanf(at + 2, "%f,%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
    dash->count = (int)v[0];
    if (dash->count < 1 || dash->count > 4) return false;
    for (int i = 0; i < 4; i++) dash->values[i] = v[1 + i];
    dash->offset = v[5];
    return true;
}

bool kui_shape_parse(const char *data, float **points, int *count) {
    *points = NULL;
    *count = 0;
    static const char head[] = "<svg width='1' height='1' viewBox='0 0 1 1'><path d='", tail[] = "'/></svg>";
    size_t length = strlen(data);
    if (length > (size_t)KUI_MAX_SHAPE_DATA * 4 || strpbrk(data, "'\"<>&") != NULL) return false;
    char *markup = malloc(length + sizeof(head) + sizeof(tail));
    if (markup == NULL) return false;
    snprintf(markup, length + sizeof(head) + sizeof(tail), "%s%s%s", head, data, tail);
    NSVGimage *svg = nsvgParse(markup, "px", 96.0f);
    free(markup);
    if (svg == NULL) return false;
    size_t total = 0;
    for (NSVGshape *shape = svg->shapes; shape; shape = shape->next)
        for (NSVGpath *path = shape->paths; path; path = path->next) total += 2 + (size_t)path->npts * 2;
    float *out = total > 0 && total <= KUI_MAX_SHAPE_DATA ? malloc(total * sizeof(float)) : NULL;
    size_t at = 0;
    for (NSVGshape *shape = out ? svg->shapes : NULL; shape; shape = shape->next)
        for (NSVGpath *path = shape->paths; path; path = path->next) {
            out[at++] = (float)path->npts;
            out[at++] = path->closed ? 1.0f : 0.0f;
            memcpy(out + at, path->pts, sizeof(float) * (size_t)path->npts * 2);
            at += (size_t)path->npts * 2;
        }
    nsvgDelete(svg);
    *points = out;
    *count = (int)at;
    return total == 0 || out != NULL;
}

static unsigned char *svg_document_pixels(KuiSvgDocument *document, int phase, const SvgDash *dash,
                                          int target_width, int target_height, int *width, int *height) {
    if (document == NULL || document->image == NULL) return NULL;
    NSVGimage *svg = (NSVGimage *)document->image;
    if (!svg->shapes) {
        unsigned char *image = svg_embedded_png(document->markup, width, height);
        if (image) return image;
    }
    int w = 0, h = 0;
    double scale = svg_fit(svg, target_width, target_height, &w, &h);
    if (scale <= 0.0) return NULL;
    unsigned char *pixels = calloc((size_t)w * (size_t)h * 4, 1);
    NSVGrasterizer *rasterizer = pixels != NULL ? nsvgCreateRasterizer() : NULL;
    if (rasterizer == NULL) {
        free(pixels);
        return NULL;
    }
    /* The parsed SVG is shared across icons. Restore exact offsets after rasterization. */
    int count = 0;
    if (phase) for (NSVGshape *shape = svg->shapes; shape; shape = shape->next)
        if (shape->strokeDashCount) count++;
    float *offsets = count ? malloc(sizeof(float) * (size_t)count) : NULL;
    if (offsets) {
        int i = 0;
        for (NSVGshape *shape = svg->shapes; shape; shape = shape->next) {
            if (!shape->strokeDashCount) continue;
            float period = 0;
            for (int j = 0; j < shape->strokeDashCount; j++) period += shape->strokeDashArray[j];
            if (shape->strokeDashCount & 1) period *= 2;
            offsets[i++] = shape->strokeDashOffset;
            shape->strokeDashOffset += period * (float)phase / 64;
        }
    }
    /* A node's dash override replaces every stroked shape's dashes for this raster only: the
     * parsed document is shared, so each shape gets its own back after. */
    struct { float array[8]; float offset; char count; } *saved = NULL;
    int stroked = 0;
    if (dash != NULL) {
        for (NSVGshape *shape = svg->shapes; shape; shape = shape->next)
            if (shape->stroke.type != NSVG_PAINT_NONE) stroked++;
        saved = stroked ? malloc(sizeof(*saved) * (size_t)stroked) : NULL;
        int i = 0;
        for (NSVGshape *shape = saved ? svg->shapes : NULL; shape; shape = shape->next) {
            if (shape->stroke.type == NSVG_PAINT_NONE) continue;
            memcpy(saved[i].array, shape->strokeDashArray, sizeof(saved[i].array));
            saved[i].offset = shape->strokeDashOffset;
            saved[i].count = shape->strokeDashCount;
            i++;
            /* An odd list repeats to make it even, as SVG does. */
            int n = dash->count;
            for (int k = 0; k < n; k++) shape->strokeDashArray[k] = dash->values[k];
            if (n & 1) { for (int k = 0; k < n; k++) shape->strokeDashArray[n + k] = dash->values[k]; n *= 2; }
            shape->strokeDashCount = (char)n;
            shape->strokeDashOffset = dash->offset;
        }
    }
    nsvgRasterize(rasterizer, svg, 0.0f, 0.0f, (float)scale, pixels, w, h, w * 4);
    if (saved) {
        int i = 0;
        for (NSVGshape *shape = svg->shapes; shape; shape = shape->next) {
            if (shape->stroke.type == NSVG_PAINT_NONE) continue;
            memcpy(shape->strokeDashArray, saved[i].array, sizeof(saved[i].array));
            shape->strokeDashOffset = saved[i].offset;
            shape->strokeDashCount = saved[i].count;
            i++;
        }
        free(saved);
    }
    if (offsets) {
        int i = 0;
        for (NSVGshape *shape = svg->shapes; shape; shape = shape->next)
            if (shape->strokeDashCount) shape->strokeDashOffset = offsets[i++];
        free(offsets);
    }
    nsvgDeleteRasterizer(rasterizer);
    *width = w;
    *height = h;
    return pixels;
}

typedef struct KuiLookup {
    struct KuiLookup *next;
    char *key, *path;
    int w, h, bins[4][256], source_bins[3][256];
    unsigned char *source, table[768];
    KuiLiveTexture live;
} KuiLookup;

static KuiLookup *lookup_find(KuiAppRec *app, const char *key) {
    if (!app || !key || strncmp(key, "lut:", 4)) return NULL;
    for (KuiLookup *p = app->lookups; p; p = p->next)
        if (!strcmp(p->key, key)) return p;
    return NULL;
}

static void lookup_free(KuiAppRec *app, KuiLookup *p) {
    kui_live_texture_free(app, &p->live);
    free(p->source);
    SDL_free(p->key);
    SDL_free(p->path);
    free(p);
}

void kui_image_lookup_release(KuiApp handle, const char *key) {
    KuiAppRec *app = kui_internal_app(handle);
    if (!app || !key) return;
    for (KuiLookup **slot = &app->lookups; *slot; slot = &(*slot)->next) {
        KuiLookup *p = *slot;
        if (strcmp(p->key, key)) continue;
        *slot = p->next;
        lookup_free(app, p);
        return;
    }
}

int kui_image_bin(KuiApp handle, const char *key, int channel, int bin) {
    KuiLookup *p = lookup_find(kui_internal_app(handle), key);
    return p && (unsigned)channel < 4 && (unsigned)bin < 256 ? p->bins[channel][bin] : 0;
}

void kui_image_intrinsic(KuiAppRec *app, const char *path, int *width, int *height) {
    *width = 0;
    *height = 0;
    if (app == NULL || path == NULL || path[0] == '\0') return;
    KuiLookup *lut = lookup_find(app, path);
    if (lut) { *width = lut->w; *height = lut->h; return; }
    if (strncmp(path, "qr:", 3) == 0) { *width = *height = 200; return; }
    if (kui_player_image_size(path, width, height) || kui_camera_image_size(path, width, height)) return;
    bool loading = false;
    if (kui_remote_file(app, path, false, &path, &loading) && path == NULL) return;
    uint64_t hash = inline_svg_hash(path);
    if (hash != 0) {
        KuiSvgDocument *document = kui_svg_document_find(app, hash);
        if (document != NULL && svg_document_parse(app, document)) {
            *width = (int)(document->width + 0.5);
            *height = (int)(document->height + 0.5);
        }
        return;
    }
    double w = 0.0;
    double h = 0.0;
    if (!kui_image_intrinsic_size(path, &w, &h)) return;
    *width = (int)(w + 0.5);
    *height = (int)(h + 0.5);
}

/* Creates and fills an RGBA texture from CPU pixels. Background paints use it; images go
 * through the mipmapped path below. */
static SDL_GPUTexture *create_rgba_texture(KuiAppRec *app, const unsigned char *pixels, int w, int h) {
    if (app == NULL || pixels == NULL || w <= 0 || h <= 0) return NULL;
    app->texture_epoch++;
    if (soft_images(app)) return soft_image(pixels, w, h);
    if (app->gpu == NULL) return NULL;
    SDL_GPUTexture *texture = SDL_CreateGPUTexture(app->gpu, &(SDL_GPUTextureCreateInfo){
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = (Uint32)w,
        .height = (Uint32)h,
        .layer_count_or_depth = 1,
        .num_levels = 1,
        .sample_count = SDL_GPU_SAMPLECOUNT_1,
    });
    if (texture == NULL) return NULL;
    SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(app->gpu,
        &(SDL_GPUTransferBufferCreateInfo){
            .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
            .size = (Uint32)(w * h * 4),
        });
    if (transfer == NULL) {
        SDL_ReleaseGPUTexture(app->gpu, texture);
        return NULL;
    }
    unsigned char *mapped = SDL_MapGPUTransferBuffer(app->gpu, transfer, false);
    memcpy(mapped, pixels, (size_t)w * (size_t)h * 4);
    SDL_UnmapGPUTransferBuffer(app->gpu, transfer);
    SDL_GPUCommandBuffer *command = SDL_AcquireGPUCommandBuffer(app->gpu);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(command);
    SDL_UploadToGPUTexture(copy,
                           &(SDL_GPUTextureTransferInfo){.transfer_buffer = transfer,
                                                         .pixels_per_row = (Uint32)w,
                                                         .rows_per_layer = (Uint32)h},
                           &(SDL_GPUTextureRegion){.texture = texture, .w = (Uint32)w,
                                                   .h = (Uint32)h, .d = 1},
                           false);
    SDL_EndGPUCopyPass(copy);
    SDL_SubmitGPUCommandBuffer(command);
    SDL_ReleaseGPUTransferBuffer(app->gpu, transfer);
    return texture;
}

/* A live curves update or a video rewrites a whole picture every frame. Keep one texture and one
 * transfer buffer for it, and write the pixels straight into the upload buffer, so a frame does not
 * allocate GPU resources or copy an intermediate bitmap. */
bool kui_live_texture_soft(const KuiAppRec *app) { return soft_images(app); }

void kui_live_texture_free(KuiAppRec *app, KuiLiveTexture *live) {
    if (app != NULL) {
        release_texture(app, live->texture);
        if (app->gpu != NULL && live->transfer != NULL) SDL_ReleaseGPUTransferBuffer(app->gpu, live->transfer);
    }
    memset(live, 0, sizeof(*live));
}

unsigned char *kui_live_texture_begin(KuiAppRec *app, KuiLiveTexture *live, int width, int height, bool bgra) {
    app->texture_epoch++;
    if (live->texture != NULL && (live->width != width || live->height != height || live->bgra != bgra))
        kui_live_texture_free(app, live);
    live->width = width;
    live->height = height;
    live->bgra = bgra;
    if (soft_images(app)) {
        if (!live->texture) live->texture = soft_image(NULL, width, height);
        return live->texture ? ((KuiSoftImage *)live->texture)->rgba : NULL;
    }
    if (app->gpu == NULL) return NULL;
    if (live->texture == NULL) {
        live->texture = SDL_CreateGPUTexture(app->gpu, &(SDL_GPUTextureCreateInfo){
            .type = SDL_GPU_TEXTURETYPE_2D,
            .format = bgra ? SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
            .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
            .width = (Uint32)width,
            .height = (Uint32)height,
            .layer_count_or_depth = 1,
            .num_levels = 1,
            .sample_count = SDL_GPU_SAMPLECOUNT_1,
        });
        if (live->texture == NULL) return NULL;
    }
    if (live->transfer == NULL) {
        live->transfer = SDL_CreateGPUTransferBuffer(app->gpu, &(SDL_GPUTransferBufferCreateInfo){
            .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
            .size = (Uint32)width * (Uint32)height * 4,
        });
        if (live->transfer == NULL) return NULL;
    }
    /* The GPU may still read the buffer of the last frame, so SDL takes another one then. */
    return SDL_MapGPUTransferBuffer(app->gpu, live->transfer, true);
}

bool kui_live_texture_end(KuiAppRec *app, KuiLiveTexture *live) {
    if (soft_images(app)) return live->texture != NULL;
    if (live->transfer == NULL || live->texture == NULL) return false;
    SDL_UnmapGPUTransferBuffer(app->gpu, live->transfer);
    SDL_GPUCommandBuffer *command = SDL_AcquireGPUCommandBuffer(app->gpu);
    if (command == NULL) return false;
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(command);
    if (copy == NULL) {
        SDL_SubmitGPUCommandBuffer(command);
        return false;
    }
    SDL_UploadToGPUTexture(copy,
                           &(SDL_GPUTextureTransferInfo){.transfer_buffer = live->transfer,
                                                         .pixels_per_row = (Uint32)live->width,
                                                         .rows_per_layer = (Uint32)live->height},
                           &(SDL_GPUTextureRegion){.texture = live->texture, .w = (Uint32)live->width,
                                                   .h = (Uint32)live->height, .d = 1},
                           false);
    SDL_EndGPUCopyPass(copy);
    SDL_SubmitGPUCommandBuffer(command);
    return true;
}

/* A failed decode is remembered, so a missing icon costs one probe rather than
 * one per frame. The first failure for a path is reported on stderr. */
static void remember_missing_image(KuiAppRec *app, const char *path, const char *asset,
                                   KuiImageEntry *cached, int target_width, int target_height,
                                   bool themed) {
    Uint64 retry_at = SDL_GetTicks() + KUI_IMAGE_RETRY_MS;
    if (cached != NULL) {
        cached->retry_at = retry_at;
        return;
    }
    bool reported = false;
    for (int i = 0; i < app->image_count; i++) {
        if (app->images[i].texture == NULL && strcmp(app->images[i].path, path) == 0) reported = true;
    }
    if (!reported) {
        if (access(asset, R_OK) != 0) {
            fprintf(stderr, "kui: image not found: %s (looked in the working directory, the bundle's Resources folder and the folders around the executable)\n", path);
        } else {
            fprintf(stderr, "kui: image could not be decoded: %s\n", path);
        }
    }
    if (store_image(app, path, 0, 0, target_width, target_height, themed, NULL)) {
        app->images[app->image_count - 1].retry_at = retry_at;
    }
}

/* An icon that scales hands the renderer a new target size every frame, and a size-keyed cache would
 * then rasterise it on every frame. While it resizes, snap the size to a coarse ladder: the quad draws
 * the texture into its own rectangle, so a rounded-up rasterisation only trades a little resolution
 * for hitting the cache. An image at rest asks for its exact size, since drawing a larger raster into
 * a smaller box resamples it and softens every edge. */
static int quantised_extent(int value) {
    if (value <= 0) return 1;
    if (value <= 64) return (value + 7) & ~7;
    if (value <= 256) return (value + 15) & ~15;
    return (value + 31) & ~31;
}

bool kui_image_lookup_source(KuiApp handle, int slot, const char *path) {
    KuiAppRec *app = kui_internal_app(handle);
    if (!app || slot < 0 || !path) return false;
    char key[32];
    SDL_snprintf(key, sizeof(key), "lut:%d", slot);
    KuiLookup *old = lookup_find(app, key);
    if (old && !strcmp(old->path, path)) return true;
    KuiLookup *p = calloc(1, sizeof(*p));
    if (!p) return false;
    p->key = SDL_strdup(key);
    p->path = SDL_strdup(path);
    const char *asset = resolved_asset(path);
    if (asset) p->source = kui_image_pixels(asset, &p->w, &p->h);
    if (!p->source || !p->path || !p->key) { lookup_free(app, p); return false; }
    size_t pixels = (size_t)p->w * (size_t)p->h;
    for (size_t j = 0; j < pixels; j++) {
        p->source_bins[0][p->source[j * 4]]++;
        p->source_bins[1][p->source[j * 4 + 1]]++;
        p->source_bins[2][p->source[j * 4 + 2]]++;
    }
    kui_image_lookup_release(handle, key);
    p->next = app->lookups;
    app->lookups = p;
    return true;
}

bool kui_image_lookup(KuiApp handle, int slot, const double *values, int count) {
    KuiAppRec *app = kui_internal_app(handle);
    char key[32];
    SDL_snprintf(key, sizeof(key), "lut:%d", slot);
    KuiLookup *p = lookup_find(app, key);
    if (!p || !values || count != 768) return false;
    unsigned char table[768];
    for (int i = 0; i < count; ++i) {
        if (!isfinite(values[i]) || values[i] < 0 || values[i] > 255) return false;
        table[i] = (unsigned char)nearbyint(values[i]);
    }
    if (p->live.texture && !memcmp(p->table, table, sizeof(table))) return true;
    size_t size = (size_t)p->w * p->h * 4;
    unsigned char *rgba = kui_live_texture_begin(app, &p->live, p->w, p->h, false);
    if (rgba == NULL) return false;
    int bins[4][256] = {{0}};
    const unsigned char *restrict src = p->source;
    const unsigned char *restrict tr = table, *restrict tg = table + 256, *restrict tb = table + 512;
    uint32_t luma[4][256] = {{0}};
    /* Four independent luma accumulators break the count-dependency chain and give the table
     * lookups instruction-level parallelism; RGBA is written as one aligned 32-bit store. */
#define KUI_LOOKUP_PIXEL(offset, acc) do { \
        int r = tr[src[offset]], g = tg[src[(offset) + 1]], b = tb[src[(offset) + 2]]; \
        uint32_t px = (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | ((uint32_t)src[(offset) + 3] << 24); \
        memcpy(rgba + (offset), &px, 4); \
        luma[acc][(54 * r + 183 * g + 19 * b) >> 8]++; \
    } while (0)
    size_t i = 0;
    for (; i + 16 <= size; i += 16) {
        KUI_LOOKUP_PIXEL(i, 0);
        KUI_LOOKUP_PIXEL(i + 4, 1);
        KUI_LOOKUP_PIXEL(i + 8, 2);
        KUI_LOOKUP_PIXEL(i + 12, 3);
    }
    for (; i < size; i += 4) KUI_LOOKUP_PIXEL(i, 0);
#undef KUI_LOOKUP_PIXEL
    for (int v = 0; v < 256; v++)
        bins[0][v] = (int)(luma[0][v] + luma[1][v] + luma[2][v] + luma[3][v]);
    /* RGB channels map independently: remap the cached source histogram instead of counting
     * 2.4 million extra increments during the pixel loop. */
    for (int c = 0; c < 3; c++) {
        for (int v = 0; v < 256; v++)
            if (p->source_bins[c][v] != 0) bins[c+1][table[c * 256 + v]] += p->source_bins[c][v];
    }
    if (!kui_live_texture_end(app, &p->live)) return false;
    memcpy(p->bins, bins, sizeof(bins));
    memcpy(p->table, table, sizeof(table));
    return true;
}

/* Gives drawn art the theme's colours. Neighbouring pixels mostly repeat, so one remembered colour
 * saves nearly all the conversions. */
static void theme_pixels(unsigned char *pixels, int width, int height) {
    uint32_t last = 0, shown = 0;
    for (size_t i = 0; i < (size_t)width * (size_t)height * 4; i += 4) {
        if (pixels[i + 3] == 0) continue;
        uint32_t color = (uint32_t)pixels[i] << 24 | (uint32_t)pixels[i + 1] << 16 | (uint32_t)pixels[i + 2] << 8 | 0xFFu;
        if (color != last) {
            last = color;
            shown = kui_theme_color(color);
        }
        pixels[i] = (unsigned char)(shown >> 24);
        pixels[i + 1] = (unsigned char)(shown >> 16);
        pixels[i + 2] = (unsigned char)(shown >> 8);
    }
}

SDL_GPUTexture *kui_image_get(KuiAppRec *app, const KuiNodeRec *owner, const char *path, int target_width,
                              int target_height, bool exact, bool themed, bool *loading, int *width, int *height) {
    *width = 0;
    *height = 0;
    *loading = false;
    if (!exact) {
        target_width = quantised_extent(target_width);
        target_height = quantised_extent(target_height);
    }
    if (app == NULL || path == NULL || path[0] == '\0' || (app->gpu == NULL && !app->software)) {
        return NULL;
    }
    KuiLookup *lut = lookup_find(app, path);
    if (lut) { *width = lut->w; *height = lut->h; return lut->live.texture; }
    if (strncmp(path, "video:", 6) == 0) return kui_player_image(app, path, target_width, target_height, width, height);
    if (strncmp(path, "camera:", 7) == 0) return kui_camera_image(app, path, target_width, target_height, width, height);
    if (kui_web_image_name(path)) return kui_web_image(app, path, width, height);
    if (kui_remote_file(app, path, true, &path, loading) && path == NULL) return NULL;
    int first = owner ? owner->first_child : -1;
    char variant[512];
    const char *qr = strncmp(path, "qr:", 3) == 0 ? path + 3 : NULL;
    if (qr != NULL) { /* the text may be longer than the name of a cached image */
        uint64_t hash = 14695981039346656037u;
        for (const char *c = qr; *c != '\0'; c++) hash = (hash ^ (unsigned char)*c) * 1099511628211u;
        SDL_snprintf(variant, sizeof(variant), "qr:%016llx:%zu", (unsigned long long)hash, strlen(qr));
        path = variant;
    }
    if (first >= 0) {
        SDL_snprintf(variant, sizeof(variant), "%s#s%016llx", path, (unsigned long long)svg_part_hash(app, first));
        path = variant;
    }
    themed = themed && (inline_svg_hash(path) != 0 || strncmp(path, "paint:", 6) == 0 || svg_path(path));
    KuiImageEntry *cached = find_image(app, path, target_width, target_height, themed);
    if (cached != NULL && (cached->texture != NULL || SDL_GetTicks() < cached->retry_at)) {
        cached->last_used = app->frame;
        *width = cached->width;
        *height = cached->height;
        return cached->texture;
    }
    int w = 0;
    int h = 0;
    /* A background paint is rasterized here and cached like an image: "paint:<hash>:<w>x<h>". */
    if (strncmp(path, "paint:", 6) == 0) {
        unsigned long long hash = 0;
        int pw = 0, ph = 0;
        if (sscanf(path + 6, "%llx:%dx%d", &hash, &pw, &ph) == 3 && pw > 0 && ph > 0) {
            KuiPaint *paint = kui_paint_find(app, (uint64_t)hash);
            unsigned char *pixels = kui_paint_pixels(paint, pw, ph);
            if (pixels == NULL) return NULL;
            if (themed) theme_pixels(pixels, pw, ph);
            /* Interpolate coverage with colour. Straight RGBA would blend
             * transparent black into the edge of moving white paint. */
            for (size_t i = 0; i < (size_t)pw * ph * 4; i += 4) {
                unsigned a = pixels[i + 3];
                if (a == 255) continue;
                for (int k = 0; k < 3; k++) pixels[i + k] = (pixels[i + k] * a + 127) / 255;
            }
            w = pw;
            h = ph;
            SDL_GPUTexture *texture = create_rgba_texture(app, pixels, w, h);
            free(pixels);
            if (texture == NULL) return NULL;
            if (!store_image(app, path, w, h, target_width, target_height, themed, texture)) {
                release_texture(app, texture);
                return NULL;
            }
            *width = w;
            *height = h;
            return texture;
        }
        return NULL;
    }
    /* Dash variants of one drawing come and go while a dash transition runs, one per frame. Keep
     * the newest few and release the rest, so an animation never accumulates textures. */
    SvgDash dash;
    if (first >= 0 || parse_dash(path, &dash)) {
        const char *suffix = first >= 0 ? "#s" : "#d";
        size_t base = (size_t)(strstr(path, suffix) - path);
        int variants = 0;
        for (int i = 0; i < app->image_count; i++)
            if (strncmp(app->images[i].path, path, base) == 0 && strstr(app->images[i].path, suffix) != NULL) variants++;
        for (int i = 0; i < app->image_count && variants >= KUI_DASH_VARIANTS; i++) {
            if (strncmp(app->images[i].path, path, base) != 0 || strstr(app->images[i].path, suffix) == NULL) continue;
            /* A quad of this frame may already hold the texture: the same drawing with another dash. */
            if (app->images[i].last_used >= app->frame) continue;
            release_texture(app, app->images[i].texture);
            memmove(&app->images[i], &app->images[i + 1], (size_t)(app->image_count - i - 1) * sizeof(app->images[0]));
            app->image_count--;
            variants--;
            i--;
        }
    }
    uint64_t document_hash = inline_svg_hash(path);
    KuiSvgDocument *document = document_hash != 0 ? kui_svg_document_find(app, document_hash) : NULL;
    if (document != NULL && !svg_document_parse(app, document)) document = NULL;
    KuiSvgDocument frame;
    NSVGimage *animated = NULL;
    if (document && first >= 0) {
        char *copy = strdup(document->markup);
        if (!copy) return NULL;
        animated = svg_parse_parts(app, first, copy);
        free(copy);
        if (!animated) return NULL;
        frame = *document;
        frame.image = animated;
        document = &frame;
    }
    const char *symbol = system_symbol(path);
    const char *asset = document == NULL && symbol == NULL ? resolved_asset(path) : path;
    bool svg = document != NULL || symbol != NULL || svg_path(asset);
    unsigned char *pixels = NULL;
    if (qr != NULL) {
        pixels = kui_qr_pixels(qr, target_width, target_height, &w, &h);
    } else if (symbol != NULL) {
        w = target_width;
        h = target_height;
        pixels = kui_platform_symbol_pixels(symbol, w, h);
    } else if (document != NULL) {
        app->svg_rasters++;
        pixels = svg_document_pixels(document, strchr(path, '#') ? atoi(strchr(path, '#') + 1) : 0,
                                     parse_dash(path, &dash) ? &dash : NULL, target_width, target_height, &w, &h);
    } else if (svg) {
        app->svg_rasters++;
        pixels = svg_pixels(app, asset, target_width, target_height, &w, &h);
    } else if (asset != NULL) {
        /* The target is already in device pixels. */
        int wanted = decode_side(path, target_width, target_height);
        if (!loads_in_background(app, path)) {
            Uint64 start = SDL_GetTicksNS();
            pixels = kui_image_decode(asset, wanted, &w, &h);
            app->image_waited += SDL_GetTicksNS() - start;
        } else if (!kui_image_loader_ask(app, path, asset, target_width, target_height, wanted, &pixels, &w, &h)) {
            KuiImageEntry *other = stand_in(app, path);
            *loading = true;
            if (other == NULL) return NULL;
            other->last_used = app->frame;
            *width = other->width;
            *height = other->height;
            return other->texture;
        }
    }
    /* An SVG that only wraps a bitmap is a photo too. */
    bool adapts = themed && !(document != NULL && ((NSVGimage *)document->image)->shapes == NULL);
    if (animated) nsvgDelete(animated);
    if (pixels == NULL || w <= 0 || h <= 0) {
        free(pixels);
        if (document == NULL) remember_missing_image(app, path, asset, cached, target_width, target_height, themed);
        return NULL;
    }
    if (adapts) theme_pixels(pixels, w, h);
    app->texture_epoch++;
    if (soft_images(app)) {
        SDL_GPUTexture *image = soft_image(pixels, w, h);
        free(pixels);
        if (image == NULL) return NULL;
        if (cached != NULL) {
            cached->width = w;
            cached->height = h;
            cached->texture = image;
            cached->last_used = app->frame;
            app->image_budget_pending = true;
        } else if (!store_image(app, path, w, h, target_width, target_height, themed, image)) {
            release_texture(app, image);
            return NULL;
        }
        *width = w;
        *height = h;
        return image;
    }
    /* A picture that decoded well past the size it shows at samples trilinearly from a full mip
     * chain: sharp, with no shimmer. One decoded to its size, or an SVG drawn at it, needs none. */
    Uint32 levels = 1;
    if (!svg && needs_mips(w, h, target_width, target_height)) {
        for (int side = w > h ? w : h; side > 1; side >>= 1) levels++;
    }
    SDL_GPUTexture *texture = SDL_CreateGPUTexture(app->gpu, &(SDL_GPUTextureCreateInfo){
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | (levels > 1 ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET : 0),
        .width = (Uint32)w,
        .height = (Uint32)h,
        .layer_count_or_depth = 1,
        .num_levels = levels,
        .sample_count = SDL_GPU_SAMPLECOUNT_1,
    });
    if (texture == NULL) {
        free(pixels);
        return NULL;
    }
    SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(app->gpu,
        &(SDL_GPUTransferBufferCreateInfo){
            .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
            .size = (Uint32)(w * h * 4),
        });
    if (transfer == NULL) {
        SDL_ReleaseGPUTexture(app->gpu, texture);
        free(pixels);
        return NULL;
    }
    unsigned char *mapped = SDL_MapGPUTransferBuffer(app->gpu, transfer, false);
    memcpy(mapped, pixels, (size_t)w * (size_t)h * 4);
    SDL_UnmapGPUTransferBuffer(app->gpu, transfer);
    free(pixels);
    SDL_GPUCommandBuffer *command = SDL_AcquireGPUCommandBuffer(app->gpu);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(command);
    SDL_UploadToGPUTexture(copy,
                           &(SDL_GPUTextureTransferInfo){.transfer_buffer = transfer,
                                                         .pixels_per_row = (Uint32)w,
                                                         .rows_per_layer = (Uint32)h},
                           &(SDL_GPUTextureRegion){.texture = texture,
                                                   .w = (Uint32)w,
                                                   .h = (Uint32)h,
                                                   .d = 1},
                           false);
    SDL_EndGPUCopyPass(copy);
    if (levels > 1) SDL_GenerateMipmapsForGPUTexture(command, texture);
    /* No wait for the upload: the frame that draws the texture is submitted after it, on the same
     * queue, and SDL keeps the transfer buffer until the copy completes. */
    SDL_ReleaseGPUTransferBuffer(app->gpu, transfer);
    if (!SDL_SubmitGPUCommandBuffer(command)) {
        SDL_ReleaseGPUTexture(app->gpu, texture);
        return NULL;
    }
    if (cached != NULL) {
        cached->width = w;
        cached->height = h;
        cached->texture = texture;
        cached->last_used = app->frame;
        app->image_budget_pending = true;
    } else if (!store_image(app, path, w, h, target_width, target_height, themed, texture)) {
        SDL_ReleaseGPUTexture(app->gpu, texture);
        return NULL;
    }
    *width = w;
    *height = h;
    return texture;
}


void kui_image_shutdown(KuiAppRec *app) {
    if (app == NULL) {
        return;
    }
    kui_image_loader_stop(app);
    while (app->lookups) {
        KuiLookup *p = app->lookups;
        app->lookups = p->next;
        lookup_free(app, p);
    }
    kui_player_forget_textures(app);
    kui_camera_forget_textures(app);
    kui_web_forget_textures(app);
    for (int i = 0; i < app->image_count; i++) release_texture(app, app->images[i].texture);
    for (int i = 0; i < app->svg_cache_count; i++) {
        if (app->svg_cache[i].image != NULL) nsvgDelete((NSVGimage *)app->svg_cache[i].image);
        app->svg_cache[i].image = NULL;
    }
    app->svg_cache_count = 0;
    for (int i = 0; i < app->svg_document_count; i++) {
        if (app->svg_documents[i].image != NULL) nsvgDelete((NSVGimage *)app->svg_documents[i].image);
        free(app->svg_documents[i].markup);
    }
    free(app->svg_documents);
    app->svg_documents = NULL;
    for (int i = 0; i < app->tinted_count; i++) free(app->tinted_markups[i].markup);
    free(app->tinted_markups);
    app->tinted_markups = NULL;
    app->tinted_count = 0;
    app->tinted_capacity = 0;
    app->svg_document_count = 0;
    app->svg_document_capacity = 0;
    free(app->images);
    app->images = NULL;
    app->image_count = 0;
    app->image_capacity = 0;
}

const char *kui_image_file(const char *path) { return path != NULL ? resolved_asset(path) : NULL; }

unsigned char *kui_image_pixels(const char *file, int *width, int *height) {
    unsigned char *pixels = kui_picture_load(file, width, height);
    return pixels != NULL ? pixels : kui_platform_decode_image(file, width, height);
}

/* A cover's tone for the gradient a page header draws behind it: the average of the image's
 * pixels, weighted toward saturated ones (as a music app picks an accent from artwork), then
 * darkened so white text stays readable on it. 0x535353FF when the file can't be read. */
uint32_t kui_image_accent_color(const char *path) {
    const char *asset = resolved_asset(path);
    int w = 0, h = 0;
    unsigned char *pixels = asset != NULL ? kui_image_pixels(asset, &w, &h) : NULL;
    if (pixels == NULL) return 0x535353FF;
    double r = 0, g = 0, b = 0, weight = 0;
    int step = (w * h) / 4096 + 1;
    for (int i = 0; i < w * h; i += step) {
        double pr = pixels[i * 4], pg = pixels[i * 4 + 1], pb = pixels[i * 4 + 2];
        double hi = fmax(pr, fmax(pg, pb)), lo = fmin(pr, fmin(pg, pb));
        double sat = hi > 0 ? (hi - lo) / hi : 0;
        double k = 0.15 + sat * sat * (hi / 255.0);
        r += pr * k; g += pg * k; b += pb * k; weight += k;
    }
    free(pixels);
    r /= weight; g /= weight; b /= weight;
    /* Keep the hue, cap the brightness: dark header tones sit around 35-55% lightness. */
    double hi = fmax(r, fmax(g, b));
    double scale = hi > 150.0 ? 150.0 / hi : 1.0;
    if (hi * scale < 60.0 && hi > 0) scale = 60.0 / hi;
    uint32_t cr = (uint32_t)fmin(255.0, r * scale), cg = (uint32_t)fmin(255.0, g * scale), cb = (uint32_t)fmin(255.0, b * scale);
    return (cr << 24) | (cg << 16) | (cb << 8) | 0xFFu;
}
