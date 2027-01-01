#include "internal.h"

#include <hb-ft.h>
#include <hb.h>
#include <hb-ot.h>
#include <graphemebreak.h>
#include FT_MULTIPLE_MASTERS_H
#include FT_OUTLINE_H
#include FT_TRUETYPE_TABLES_H
#include <linebreak.h>
#include <fribidi/fribidi.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#ifdef _WIN32
#include <io.h>
#define access _access
#ifndef R_OK
#define R_OK 4
#endif
#else
#include <unistd.h>
#endif

#ifndef KUI_SOURCE_DIR
#define KUI_SOURCE_DIR "."
#endif
/* Where `cmake --install` put the assets: an app built against an installed engine, whose source
 * folder is gone, finds the bundled fonts there. */
#ifndef KUI_INSTALL_DIR
#define KUI_INSTALL_DIR "."
#endif

/* Start small and let the existing between-frame growth double as needed: most native screens
 * fit in 512², while dense glyph sets still grow to 1024² and beyond up to the same ceiling. */
#define KUI_ATLAS_WIDTH 512
#define KUI_ATLAS_HEIGHT 512
#define KUI_ATLAS_MAX 4096
/* Clear pixels around each glyph. A stretched glyph samples past its edge, where it must find nothing. */
#define KUI_ATLAS_GAP 1

static uint32_t next_codepoint(const char **cursor) {
    const unsigned char *s = (const unsigned char *)*cursor;
    if (s[0] == 0) {
        return 0;
    }
    uint32_t cp = 0;
    int extra = 0;
    if (s[0] < 0x80) {
        cp = s[0];
        extra = 0;
    } else if ((s[0] & 0xE0) == 0xC0) {
        cp = s[0] & 0x1F;
        extra = 1;
    } else if ((s[0] & 0xF0) == 0xE0) {
        cp = s[0] & 0x0F;
        extra = 2;
    } else if ((s[0] & 0xF8) == 0xF0) {
        cp = s[0] & 0x07;
        extra = 3;
    } else {
        *cursor += 1;
        return 0xFFFD;
    }
    for (int i = 1; i <= extra; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            *cursor += (size_t)i;
            return 0xFFFD;
        }
        cp = (cp << 6) | (s[i] & 0x3F);
    }
    *cursor += (size_t)(extra + 1);
    return cp;
}

static const char *first_existing(const char *const *paths, int count) {
    for (int i = 0; i < count; i++) {
        if (access(paths[i], R_OK) == 0) {
            return paths[i];
        }
#ifdef SDL_PLATFORM_ANDROID
        /* APK assets are virtual files exposed by SDL_IO, not POSIX access(): open one to see
         * that the package has it, so a missing font falls through to the next candidate. */
        if (strncmp(paths[i], "assets/", 7) == 0) {
            SDL_IOStream *io = SDL_IOFromFile(paths[i] + 7, "rb");
            if (io != NULL) {
                SDL_CloseIO(io);
                return paths[i] + 7;
            }
        }
#endif
    }
    return NULL;
}

/* A bundled asset: beside the executable or in a macOS bundle's Resources first, then in the
 * source folder this engine was built from, then where `cmake --install` put it. A package
 * manager's build deletes its source folder, so its apps reach the installed copy. */
static const char *bundled_path(const char *relative) {
    static char buffer[1024];
    const char *base = SDL_GetBasePath();
    if (base != NULL) {
        snprintf(buffer, sizeof(buffer), "%s../Resources/%s", base, relative);
        if (access(buffer, R_OK) == 0) return buffer;
        snprintf(buffer, sizeof(buffer), "%s%s", base, relative);
        if (access(buffer, R_OK) == 0) return buffer;
    }
    snprintf(buffer, sizeof(buffer), "%s/%s", KUI_SOURCE_DIR, relative);
    if (access(buffer, R_OK) == 0) return buffer;
    snprintf(buffer, sizeof(buffer), "%s/%s", KUI_INSTALL_DIR, relative);
    return access(buffer, R_OK) == 0 ? buffer : NULL;
}

/* Says once per run that a bundled face is missing, so its text drawing in the sans face is not
 * taken for a bug in the family. */
static void missing_font(const char *file, int family) {
    static bool said[9];
    if (family < 0 || family >= 9 || said[family]) return;
    said[family] = true;
    fprintf(stderr, "kui: assets/fonts/%s was not found beside the app, in %s or in %s; "
                    "font family %d draws with the sans face\n", file, KUI_SOURCE_DIR, KUI_INSTALL_DIR,
            family);
}

static const char *bundled_or(const char *relative, const char *const *fallbacks, int count) {
    const char *bundled = bundled_path(relative);
    return bundled != NULL ? bundled : first_existing(fallbacks, count);
}

const char *kui_math_bundled_path(void) {
    const char *relative = "assets/fonts/NewCMMath-Regular.otf";
    return bundled_or(relative, (const char *const[]){relative, "../assets/fonts/NewCMMath-Regular.otf"}, 2);
}

static const char *primary_font(KuiAppRec *app) {
    if (app->font_path[0] != '\0') {
        const char *bundled = bundled_path(app->font_path);
        if (bundled != NULL) return bundled;
        if (access(app->font_path, R_OK) == 0) return app->font_path;
        static char source[2048];
        snprintf(source, sizeof(source), "%s/%s", KUI_SOURCE_DIR, app->font_path);
        if (access(source, R_OK) == 0) return source;
#ifdef SDL_PLATFORM_ANDROID
        if (strncmp(app->font_path, "assets/", 7) == 0) return app->font_path + 7;
#endif
        return NULL;
    }
    const char *env = getenv("KUI_FONT");
    if (env != NULL && access(env, R_OK) == 0) {
        return env;
    }
    const char *bundled = bundled_path("assets/fonts/InterVariable.ttf");
    if (bundled != NULL) {
        return bundled;
    }
    static const char *paths[] = {
        "assets/fonts/InterVariable.ttf",
        "../assets/fonts/InterVariable.ttf",
        "../../assets/fonts/InterVariable.ttf",
        KUI_SOURCE_DIR "/assets/fonts/InterVariable.ttf",
        /* A package that lost Inter still shows text, in the platform's own sans. */
        "/system/fonts/Roboto-Regular.ttf",
        "/System/Library/Fonts/SFNS.ttf",
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    };
    return first_existing(paths, (int)(sizeof(paths) / sizeof(paths[0])));
}

#define COUNT(list) ((int)(sizeof(list) / sizeof((list)[0])))

static const char *fallback_fonts[] = {
    "assets/fonts/NotoNaskhArabic.ttf",
    "../assets/fonts/NotoNaskhArabic.ttf",
    KUI_SOURCE_DIR "/assets/fonts/NotoNaskhArabic.ttf",
    /* The system's own Arabic face, so a package need not carry one. */
    "C:\\Windows\\Fonts\\segoeui.ttf",
    /* The cut for labels first: Android gives its bold face, and the two stand on one line. */
    "/system/fonts/NotoNaskhArabicUI-Regular.ttf",
    "/system/fonts/NotoNaskhArabic-Regular.ttf",
    "/usr/share/fonts/truetype/noto/NotoNaskhArabic-Regular.ttf",
};

static const char *hebrew_fonts[] = {
    "assets/fonts/NotoSansHebrew.ttf",
    "../assets/fonts/NotoSansHebrew.ttf",
    KUI_SOURCE_DIR "/assets/fonts/NotoSansHebrew.ttf",
    "C:\\Windows\\Fonts\\segoeui.ttf",
    "/system/fonts/NotoSansHebrew-Regular.ttf",
    "/usr/share/fonts/truetype/noto/NotoSansHebrew-Regular.ttf",
};

static const char *devanagari_fonts[] = {
    "assets/fonts/NotoSansDevanagari.ttf",
    "../assets/fonts/NotoSansDevanagari.ttf",
    KUI_SOURCE_DIR "/assets/fonts/NotoSansDevanagari.ttf",
    "C:\\Windows\\Fonts\\Nirmala.ttc",
    "C:\\Windows\\Fonts\\Nirmala.ttf",
    "/system/fonts/NotoSansDevanagari-Regular.otf",
    "/system/fonts/NotoSansDevanagariUI-VF.ttf",
    "/usr/share/fonts/truetype/noto/NotoSansDevanagari-Regular.ttf",
};

static const char *cjk_fonts[] = {
    "assets/fonts/NotoSansCJKsc-Regular.otf",
    "../assets/fonts/NotoSansCJKsc-Regular.otf",
    KUI_SOURCE_DIR "/assets/fonts/NotoSansCJKsc-Regular.otf",
    "/System/Library/Fonts/Hiragino Sans GB.ttc",
    "/System/Library/Fonts/STHeiti Medium.ttc",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "C:\\Windows\\Fonts\\msyh.ttc",
    "C:\\Windows\\Fonts\\YuGothR.ttc",
    "/system/fonts/NotoSansCJK-Regular.ttc",
};

static void unload_face(KuiAppRec *app, int index);

/* The faces that take their advances from the platform, in apply_platform_advances. */
static bool platform_spaced(int face) {
    return face == 8 || face == 15 || face == KUI_FACE_MONO_BOLD || face == KUI_FACE_SYSTEM_ROUNDED || face == KUI_FACE_SYSTEM_SERIF ||
           face == KUI_FACE_COLOR_EMOJI;
}

/* HarfBuzz spaces the letters of some Apple fonts by their tracking table, always by the same part of the size, and no
 * feature turns that off. This is what it adds to each letter, in ems. */
static double shaper_tracking(hb_face_t *face) {
    hb_font_t *font = hb_font_create(face);
    hb_buffer_t *buffer = hb_buffer_create();
    hb_buffer_add_utf8(buffer, "n", 1, 0, 1);
    hb_buffer_guess_segment_properties(buffer);
    hb_shape(font, buffer, NULL, 0);
    unsigned int count = 0;
    const hb_glyph_info_t *info = hb_buffer_get_glyph_infos(buffer, &count);
    const hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(buffer, NULL);
    double added = count == 1 ? pos[0].x_advance - hb_font_get_glyph_h_advance(font, info[0].codepoint) : 0.0;
    hb_buffer_destroy(buffer);
    hb_font_destroy(font);
    return added / hb_face_get_upem(face);
}

static bool load_face_index_at(KuiAppRec *app, int index, const char *path, int face_index) {
    if (path == NULL || index < 0 || index >= KUI_FACE_COUNT) {
        return false;
    }
    FT_Face face = NULL;
    void *data = NULL;
    if (FT_New_Face(app->ft, path, face_index, &face) != 0) {
#ifdef SDL_PLATFORM_ANDROID
        size_t length = 0;
        data = SDL_LoadFile(path, &length);
        if (data == NULL || length > (size_t)LONG_MAX ||
            FT_New_Memory_Face(app->ft, data, (FT_Long)length, 0, &face) != 0) {
            SDL_free(data);
            return false;
        }
#else
        return false;
#endif
    }
    FT_Select_Charmap(face, FT_ENCODING_UNICODE);
    /* A slot may still hold a face. Release it, with its variation table, before the new face takes
     * the slot, so the new file is never set with the old file's axes. */
    unload_face(app, index);
    app->faces[index] = face;
    app->face_sizes[index] = 0;
    app->face_weights[index] = -1;
    hb_font_t *hb = hb_ft_font_create(face, NULL);
    if (hb == NULL) {
        FT_Done_Face(face);
        SDL_free(data);
        app->faces[index] = NULL;
        return false;
    }
    /* Keep layout advances fractional. Raster hinting must not change wraps,
     * caret stops or the width of a run at each integer font size. */
    hb_ft_font_set_load_flags(hb, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP);
    app->face_tracking[index] = platform_spaced(index) && index != KUI_FACE_COLOR_EMOJI ? shaper_tracking(hb_font_get_face(hb)) : 0.0;
    app->hb_fonts[index] = hb;
    app->face_data[index] = data;
    if (FT_HAS_MULTIPLE_MASTERS(face)) {
        FT_MM_Var *variations = NULL;
        if (FT_Get_MM_Var(face, &variations) == 0) app->face_variations[index] = variations;
    }
    /* The platform's advances are read from the file at this face's index within it, so a collection's
     * later faces (Menlo Bold) get their own. */
    app->face_path[index][0] = '\0';
    if (strlen(path) < sizeof(app->face_path[index])) {
        snprintf(app->face_path[index], sizeof(app->face_path[index]), "%s", path);
        app->face_file_index[index] = face_index;
    }
    return true;
}

/* The platform's colour emoji face, loaded once into its own slot. */
static int color_emoji_face(KuiAppRec *app) {
    if (app->faces[KUI_FACE_COLOR_EMOJI] == NULL) {
        char path[1024] = "";
        char name[256] = "";
        int face_index = 0;
        if (!kui_platform_fallback_face(0x1F600, false, path, sizeof(path), &face_index, name, sizeof(name))) return -1;
        if (!load_face_index_at(app, KUI_FACE_COLOR_EMOJI, path, face_index)) return -1;
        FT_Set_Pixel_Sizes(app->faces[KUI_FACE_COLOR_EMOJI], 0, 16);
        app->face_weights[KUI_FACE_COLOR_EMOJI] = -1;
        app->face_sizes[KUI_FACE_COLOR_EMOJI] = -1;
    }
    FT_Face face = app->faces[KUI_FACE_COLOR_EMOJI];
    return face != NULL && FT_HAS_COLOR(face) ? KUI_FACE_COLOR_EMOJI : -1;
}



static bool load_face_at(KuiAppRec *app, int index, const char *path) {
    return load_face_index_at(app, index, path, 0);
}

/* Loads the file CoreText gives the platform's system font into a slot. The named candidates
 * come first; this is where they are all absent, as on iOS, which keeps its system face off any
 * fixed path. */
static bool load_platform_system_face(KuiAppRec *app, int index, int design) {
    char path[1024];
    if (!kui_platform_system_font_path(design, path, sizeof(path))) return false;
    return load_face_at(app, index, path);
}

/* Releases the face in one slot. Shutdown and a reload of a custom slot both use it. */
static void unload_face(KuiAppRec *app, int index) {
    if (app->face_variations[index] != NULL) {
        FT_Done_MM_Var(app->ft, (FT_MM_Var *)app->face_variations[index]);
        app->face_variations[index] = NULL;
    }
    if (app->hb_fonts[index] != NULL) {
        hb_font_destroy((hb_font_t *)app->hb_fonts[index]);
        app->hb_fonts[index] = NULL;
    }
    if (app->faces[index] != NULL) {
        FT_Done_Face(app->faces[index]);
        app->faces[index] = NULL;
    }
    SDL_free(app->face_data[index]);
    app->face_data[index] = NULL;
    app->face_path[index][0] = '\0';
}

static const char *fallback_for(int index) {
    switch (index) {
    case 1:
        return bundled_or("assets/fonts/NotoNaskhArabic.ttf", fallback_fonts, COUNT(fallback_fonts));
    case 2:
        return bundled_or("assets/fonts/NotoSansHebrew.ttf", hebrew_fonts, COUNT(hebrew_fonts));
    case 3:
        return bundled_or("assets/fonts/NotoSansDevanagari.ttf", devanagari_fonts, COUNT(devanagari_fonts));
    case 4:
        return bundled_or("assets/fonts/NotoSansCJKsc-Regular.otf", cjk_fonts, COUNT(cjk_fonts));
    default:
        return NULL;
    }
}

/* A glyph waiting to go to the GPU atlas: where it lands, and where its pixels start in the staging
 * bytes. The atlas itself lives only on the GPU; a CPU copy of it would cost as much again. */
struct KuiAtlasGlyph {
    int x, y, w, h;
    size_t offset;
};

static void atlas_staged_clear(KuiAppRec *app) {
    app->atlas_staged_count = 0;
    app->atlas_staged_bytes = 0;
}

/* Room for one glyph's pixels with a clear one-pixel border, which keeps whatever the atlas held there
 * before from bleeding in through the filter. Returns the glyph's own first pixel and its row length. */
static unsigned char *atlas_stage(KuiAppRec *app, int x, int y, int w, int h, size_t *stride) {
    struct KuiAtlasGlyph glyph = {x > 0 ? x - 1 : 0, y > 0 ? y - 1 : 0, 0, 0, app->atlas_staged_bytes};
    int right = x + w + 1 < app->atlas_width ? x + w + 1 : app->atlas_width;
    int bottom = y + h + 1 < app->atlas_height ? y + h + 1 : app->atlas_height;
    glyph.w = right - glyph.x;
    glyph.h = bottom - glyph.y;
    size_t pixel = app->atlas_colored ? 4 : 1;
    /* Copy offsets must be whole pixels, and a multiple of 4 for Vulkan. */
    size_t bytes = ((size_t)glyph.w * (size_t)glyph.h * pixel + 3) & ~(size_t)3;
    if (app->atlas_staged_count == app->atlas_staged_capacity) {
        int next = app->atlas_staged_capacity > 0 ? app->atlas_staged_capacity * 2 : 64;
        struct KuiAtlasGlyph *grown = realloc(app->atlas_staged, (size_t)next * sizeof(*grown));
        if (grown == NULL) return NULL;
        app->atlas_staged = grown;
        app->atlas_staged_capacity = next;
    }
    if (app->atlas_staged_bytes + bytes > app->atlas_staging_size) {
        size_t next = app->atlas_staging_size > 0 ? app->atlas_staging_size : 64 * 1024;
        while (next < app->atlas_staged_bytes + bytes) next *= 2;
        unsigned char *grown = realloc(app->atlas_staging, next);
        if (grown == NULL) return NULL;
        app->atlas_staging = grown;
        app->atlas_staging_size = next;
    }
    memset(app->atlas_staging + glyph.offset, 0, bytes);
    app->atlas_staged[app->atlas_staged_count++] = glyph;
    app->atlas_staged_bytes += bytes;
    *stride = (size_t)glyph.w * pixel;
    return app->atlas_staging + glyph.offset + (size_t)(y - glyph.y) * *stride + (size_t)(x - glyph.x) * pixel;
}

/* Text needs only coverage, one byte a pixel. The atlas takes four once a colour glyph (an emoji) has
 * to go in it, or where the GPU has no one-byte alpha format. */
static SDL_GPUTexture *create_atlas_texture(KuiAppRec *app, int width, int height) {
    if (!app->atlas_colored && !SDL_GPUTextureSupportsFormat(app->gpu, SDL_GPU_TEXTUREFORMAT_A8_UNORM,
                                                             SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
        app->atlas_colored = true;
    }
    return SDL_CreateGPUTexture(app->gpu, &(SDL_GPUTextureCreateInfo){
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = app->atlas_colored ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM : SDL_GPU_TEXTUREFORMAT_A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = (Uint32)width,
        .height = (Uint32)height,
        .layer_count_or_depth = 1,
        .num_levels = 1,
        .sample_count = SDL_GPU_SAMPLECOUNT_1,
    });
}

bool kui_text_init_fonts(KuiAppRec *app) {
    if (FT_Init_FreeType(&app->ft) != 0) {
        return false;
    }
    app->face_count = KUI_FACE_COUNT;
    for (int i = 0; i < app->face_count; i++) {
        app->faces[i] = NULL;
        app->face_declared_weight[i] = 400;
        app->face_italic[i] = false;
    }
    /* Slots 9 and 10 hold real italic faces, so their outlines are never sheared. */
    app->face_italic[9] = true;
    app->face_italic[10] = true;
    const char *primary = primary_font(app);
    if (primary == NULL || !load_face_at(app, 0, primary)) {
        return false;
    }
    app->mono_probed = app->display_probed = false;
    const char *sans = getenv("KUI_SANS_FONT");
    if (sans == NULL || sans[0] == '\0') {
        const char *const candidates[] = {
            "/System/Library/Fonts/Supplemental/Arial.ttf",
            "/System/Library/Fonts/Helvetica.ttc",
            "/System/Library/Fonts/SFNS.ttf",
            /* Liberation Sans shares Arial's metrics, so web layouts wrap as they do elsewhere. */
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
            "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf",
            "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "C:\\Windows\\Fonts\\arial.ttf",
        };
        for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
            if (!load_face_at(app, 6, candidates[i])) continue;
            const char *bold[] = {
                "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
                "/System/Library/Fonts/Helvetica.ttc", NULL,
                "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
                "/usr/share/fonts/truetype/liberation2/LiberationSans-Bold.ttf",
                "/usr/share/fonts/liberation-sans/LiberationSans-Bold.ttf",
                "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                "C:\\Windows\\Fonts\\arialbd.ttf",
            };
            if (bold[i] != NULL && load_face_index_at(app, KUI_FACE_SANS_BOLD, bold[i], i == 1 ? 1 : 0)) {
                if (!(app->faces[KUI_FACE_SANS_BOLD]->style_flags & FT_STYLE_FLAG_BOLD))
                    unload_face(app, KUI_FACE_SANS_BOLD);
                else app->face_declared_weight[KUI_FACE_SANS_BOLD] = 700;
            }
            break;
        }
    } else {
        load_face_at(app, 6, sans);
    }
    const char *serif = getenv("KUI_SERIF_FONT");
    if (serif == NULL || serif[0] == '\0') {
        const char *const candidates[] = {
            "/System/Library/Fonts/Supplemental/Georgia.ttf",
            "/System/Library/Fonts/Supplemental/Times New Roman.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
            "C:\\Windows\\Fonts\\georgia.ttf",
            "C:\\Windows\\Fonts\\times.ttf",
        };
        for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
            if (load_face_at(app, 7, candidates[i])) break;
        }
    } else {
        load_face_at(app, 7, serif);
    }
    /* Italic text draws from the family's italic file. Its advances differ from the upright
     * face's, and Chromium lays out with them, so the upright face is sheared only when no
     * italic file loads. The italic files load only with the default families. */
    if (serif == NULL || serif[0] == '\0') {
        const char *const georgia_italic[] = {
            "/System/Library/Fonts/Supplemental/Georgia Italic.ttf",
            "C:\\Windows\\Fonts\\georgiai.ttf",
        };
        for (size_t i = 0; i < sizeof(georgia_italic) / sizeof(georgia_italic[0]); i++) {
            if (load_face_at(app, 9, georgia_italic[i])) break;
        }
    }
    if (sans == NULL || sans[0] == '\0') {
        const char *const arial_italic[] = {
            "/System/Library/Fonts/Supplemental/Arial Italic.ttf",
            "C:\\Windows\\Fonts\\ariali.ttf",
        };
        for (size_t i = 0; i < sizeof(arial_italic) / sizeof(arial_italic[0]); i++) {
            if (load_face_at(app, 10, arial_italic[i])) break;
        }
    }
    /* Face 8 is the platform UI face for font-family index 4. Where it is not
     * installed, kui_family_face maps index 4 to the sans face. */
    const char *system_ui = getenv("KUI_SYSTEM_FONT");
    if (system_ui == NULL || system_ui[0] == '\0') {
        /* system-ui elsewhere: Segoe UI on Windows, Roboto on Android, and GNOME's Cantarell or
         * Noto Sans on Linux. */
#if defined(SDL_PLATFORM_IOS)
        /* The simulator can also read the fonts of the Mac, which differ from those of iOS. */
        load_platform_system_face(app, 8, KUI_DESIGN_PLAIN);
#endif
        const char *const candidates[] = {
            "/System/Library/Fonts/SFNS.ttf",
            "C:\\Windows\\Fonts\\segoeui.ttf",
            "/system/fonts/Roboto-Regular.ttf",
            "/usr/share/fonts/opentype/cantarell/Cantarell-VF.otf",
            "/usr/share/fonts/cantarell/Cantarell-VF.otf",
            "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
            "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        };
        for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
            if (app->faces[8] != NULL || load_face_at(app, 8, candidates[i])) break;
        }
        if (app->faces[8] == NULL) load_platform_system_face(app, 8, KUI_DESIGN_PLAIN);
    } else {
        load_face_at(app, 8, system_ui);
    }
    /* The platform's rounded UI face, for font-family index 6, has a slot of its own past the custom
     * range. Where it is not installed, index 6 draws from the platform UI face. */
#if !defined(SDL_PLATFORM_IOS)
    if (!load_face_at(app, KUI_FACE_SYSTEM_ROUNDED, "/System/Library/Fonts/SFNSRounded.ttf"))
#endif
        load_platform_system_face(app, KUI_FACE_SYSTEM_ROUNDED, KUI_DESIGN_ROUNDED);
    /* Face 15 is the monospace face. Chromium resolves the design's ui-monospace, Menlo stack to
     * Menlo on macOS, and SF Mono's advances differ from it, so Menlo is the one loaded. Family
     * index 5 uses it where it is installed. */
    const char *system_mono = getenv("KUI_SYSTEM_MONO_FONT");
    if (system_mono == NULL || system_mono[0] == '\0') {
        const char *const candidates[] = {
            "/System/Library/Fonts/Menlo.ttc",
        };
        for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
            if (!load_face_at(app, 15, candidates[i])) continue;
            /* Menlo.ttc's second face is Menlo Bold, which bold monospace text takes in place of the
             * regular face's synthetic emboldening. */
            load_face_index_at(app, KUI_FACE_MONO_BOLD, candidates[i], 1);
            break;
        }
    } else {
        load_face_at(app, 15, system_mono);
    }
    app->ft_ready = true;
    app->glyph_capacity = 512;
    app->glyphs = calloc((size_t)app->glyph_capacity, sizeof(KuiGlyph));
    if (app->glyphs == NULL) return false;
    app->atlas_width = KUI_ATLAS_WIDTH;
    app->atlas_height = KUI_ATLAS_HEIGHT;
    /* Only the software renderer reads the atlas from memory. */
    if (app->gpu == NULL) {
        app->atlas_pixels = calloc((size_t)KUI_ATLAS_WIDTH * (size_t)KUI_ATLAS_HEIGHT, 4);
        if (app->atlas_pixels == NULL) return false;
    }
    return true;
}

bool kui_text_init(KuiAppRec *app) {
    if (!kui_text_init_fonts(app)) {
        return false;
    }
    if (app->gpu != NULL) {
    app->atlas_texture = create_atlas_texture(app, KUI_ATLAS_WIDTH, KUI_ATLAS_HEIGHT);
    if (app->atlas_texture == NULL) {
        return false;
    }
    }
    app->atlas_shelf_x = KUI_ATLAS_GAP;
    app->atlas_shelf_y = KUI_ATLAS_GAP;
    app->atlas_shelf_height = 0;
    return true;
}

static void paragraphs_drop(KuiAppRec *app, int frames);

void kui_text_shutdown(KuiAppRec *app) {
    if (app == NULL) {
        return;
    }
    free(app->atlas_pixels);
    app->atlas_pixels = NULL;
    free(app->atlas_staged);
    app->atlas_staged = NULL;
    app->atlas_staged_capacity = 0;
    free(app->atlas_staging);
    app->atlas_staging = NULL;
    app->atlas_staging_size = 0;
    atlas_staged_clear(app);
    free(app->glyphs);
    app->glyphs = NULL;
    app->glyph_count = 0;
    app->glyph_capacity = 0;
    for (int i = 0; i < app->text_emit_capacity; i++) free(app->text_emit_cache[i].quads);
    free(app->text_emit_cache);
    app->text_emit_cache = NULL;
    app->text_emit_capacity = 0;
    app->text_emit_count = 0;
    free(app->system_fallback);
    app->system_fallback = NULL;
    app->system_fallback_count = app->system_fallback_capacity = 0;
    for (int i = 0; i < app->measure_capacity; i++) free(app->measure_cache[i].text);
    free(app->measure_cache);
    paragraphs_drop(app, -1);
    kui_scratch_free(app);
    free(app->range_rects);
    app->range_rects = NULL;
    app->range_rect_count = app->range_rect_capacity = 0;
    app->measure_cache = NULL;
    free(app->measure_hashes);
    app->measure_hashes = NULL;
    app->measure_capacity = 0;
    app->measure_next = 0;
    for (int i = 0; i < app->face_count; i++) {
        unload_face(app, i);
    }
    app->face_count = 0;
    if (app->ft != NULL) {
        FT_Done_FreeType(app->ft);
        app->ft = NULL;
    }
    app->ft_ready = false;
}

static int font_weight(KuiAppRec *app) {
    return app->text_font_weight > 0 ? app->text_font_weight : 400;
}

/* Sizes are 26.6 fixed point, px * 64, so a span can set a fractional px size. Whole sizes
 * keep the pixel-size path they always took. */
/* The fixed strike whose pixel size best serves the requested device size. */
static int bitmap_strike(FT_Face face, double pixels) {
    int best = -1;
    for (int i = 0; i < face->num_fixed_sizes; i++) {
        double ppem = face->available_sizes[i].y_ppem / 64.0;
        if (best < 0 || (ppem >= pixels &&
                (face->available_sizes[best].y_ppem / 64.0 < pixels ||
                 ppem < face->available_sizes[best].y_ppem / 64.0)) ||
            (ppem < pixels && face->available_sizes[best].y_ppem / 64.0 < pixels &&
             ppem > face->available_sizes[best].y_ppem / 64.0)) best = i;
    }
    return best;
}

static bool set_size64(KuiAppRec *app, int size64) {
    if (!app->ft_ready || app->face_count == 0) {
        return false;
    }
    if (size64 < 64) {
        size64 = 64;
    }
    for (int i = 0; i < app->face_count; i++) {
        if (app->faces[i] == NULL) {
            continue;
        }
        FT_MM_Var *variations = (FT_MM_Var *)app->face_variations[i];
        FT_Face face = app->faces[i];
        int strike = !FT_IS_SCALABLE(face) && face->num_fixed_sizes > 0
                         ? bitmap_strike(face, (size64 / 64.0) * (app->render_scale >= 1.0 ? app->render_scale : 1.0))
                         : -1;
        bool resized = app->face_sizes[i] != size64 ||
                       (strike >= 0 && (face->size == NULL ||
                        face->size->metrics.y_ppem != face->available_sizes[strike].y_ppem / 64));
        if (resized) {
            FT_Error error;
            if (strike >= 0) {
                error = FT_Select_Size(face, strike);
            } else if (size64 % 64 == 0) {
                error = FT_Set_Pixel_Sizes(face, 0, (FT_UInt)(size64 / 64));
            } else {
                error = FT_Set_Char_Size(face, 0, (FT_F26Dot6)size64, 72, 72);
            }
            if (error != 0) {
                return false;
            }
            hb_font_set_scale((hb_font_t *)app->hb_fonts[i], size64, size64);
            hb_ft_font_changed((hb_font_t *)app->hb_fonts[i]);
            app->face_sizes[i] = size64;
        }
        int weight = font_weight(app);
        bool vary = app->face_weights[i] != weight;
        /* An optical-size axis follows the size, so a resize re-applies it. */
        for (FT_UInt axis = 0; !vary && resized && variations != NULL && axis < variations->num_axis; axis++)
            if (variations->axis[axis].tag == HB_TAG('o', 'p', 's', 'z')) vary = true;
        if (vary) {
            bool variable_weight = false;
            if (variations != NULL && variations->num_axis <= 16) {
                FT_Fixed coords[16];
                for (FT_UInt axis = 0; axis < variations->num_axis; axis++) {
                    FT_Var_Axis *a = &variations->axis[axis];
                    coords[axis] = a->def;
                    if (a->tag == HB_TAG('w', 'g', 'h', 't')) {
                        coords[axis] = (FT_Fixed)weight * 65536;
                        variable_weight = true;
                    } else if (a->tag == HB_TAG('o', 'p', 's', 'z')) {
                        /* CSS font-optical-sizing:auto tracks the used size in px. */
                        coords[axis] = (FT_Fixed)size64 * 1024;
                    }
                    if (coords[axis] < a->minimum) coords[axis] = a->minimum;
                    if (coords[axis] > a->maximum) coords[axis] = a->maximum;
                }
                if (FT_Set_Var_Design_Coordinates(app->faces[i], variations->num_axis, coords) != 0) return false;

                hb_ft_font_changed((hb_font_t *)app->hb_fonts[i]);
            }
            const char *bold_env = getenv("KUI_BOLD_SCALE");
            double bold_scale = bold_env != NULL ? atof(bold_env) : 0.25;
            /* A variable face takes its weight from the axis, and a real bold face (Menlo Bold) is already
             * bold, so neither is emboldened. */
            /* A static face is emboldened by the part of the requested weight its file does not supply.
             * A custom face already at the requested weight, or heavier, is not thinned. */
            int extra = weight - app->face_declared_weight[i];
            if ((i >= KUI_FONT_SLOT_FIRST || app->face_declared_weight[i] > 400) && extra < 0) extra = 0;
            float embolden = (variable_weight || i == KUI_FACE_MONO_BOLD || i == KUI_FACE_SANS_BOLD) ? 0.0f
                : (float)((double)extra / (300.0 * 24.0) * bold_scale);
            app->face_embolden[i] = embolden;
            /* Synthetic weight changes ink, while retaining the static face's
             * advance widths. Variable fonts supply their own weighted metrics. */
            hb_font_set_synthetic_bold((hb_font_t *)app->hb_fonts[i], embolden, embolden, true);
            app->face_weights[i] = weight;
        }
    }
    return true;
}

static bool set_size(KuiAppRec *app, double size) {
    return set_size64(app, (int)llround(fmax(size, 1.0) * 64.0));
}

/* The element's primary face: the family's face when it is loaded. */
static FT_Face primary_face(KuiAppRec *app) {
    int face = app->text_face;
    if (face > 0 && face < app->face_count && app->faces[face] != NULL) return app->faces[face];
    return app->faces[0];
}

/* Probe optional bundled families once, on first selection. Inline spans
 * can select a family after the surrounding run has already set its size. */
static void ensure_bundled_family(KuiAppRec *app, int family) {
    bool mono = family == 1;
    bool *probed = mono ? &app->mono_probed : &app->display_probed;
    if (*probed) return;
    *probed = true;
    const char *relative = mono ? "assets/fonts/JetBrainsMono-Regular.ttf" : "assets/fonts/LexendDeca-Regular.ttf";
    const char *parent = mono ? "../assets/fonts/JetBrainsMono-Regular.ttf" : "../assets/fonts/LexendDeca-Regular.ttf";
    const char *path = bundled_or(relative, (const char *const[]){relative, parent}, 2);
    if (!path) {
        missing_font(mono ? "JetBrainsMono-Regular.ttf" : "LexendDeca-Regular.ttf", family);
        return;
    }
    if (load_face_at(app, mono ? 5 : KUI_FACE_DISPLAY, path) && app->face_sizes[0] > 0)
        set_size64(app, app->face_sizes[0]);
}

/* Font-family index to face slot: 1 mono, 2 serif, 3 sans, 4 platform UI face,
 * 5 platform monospace face, 6 platform rounded UI face, 7 the bundled display face. Index 4 falls back to the sans face and
 * index 5 to the bundled mono face where the platform face is absent; index 6 falls back to the
 * platform UI face. KUI_FONT_FAMILY_CUSTOM + slot draws from a custom face, and from the sans face
 * until its file loads. */
int kui_family_face(KuiAppRec *app, int family) {
    if (family >= KUI_FONT_FAMILY_CUSTOM) {
        int slot = family - KUI_FONT_FAMILY_CUSTOM;
        if (slot >= KUI_FONT_SLOT_FIRST && slot < KUI_FONT_SLOT_FIRST + KUI_FONT_SLOT_COUNT &&
            app->faces[slot] != NULL) {
            return slot;
        }
        return 6;
    }
    switch (family) {
    case 1: ensure_bundled_family(app, 1); return 5;
    case 2: return 7;
    case 3: return 6;
    /* With no platform UI face, the bundled Inter: a UI face with tabular figures, closer to
     * system-ui than Arial. */
    case 4: return app->faces[8] != NULL ? 8 : 0;
    case 5: return app->faces[15] != NULL ? 15 : kui_family_face(app, 1);
    case 6: return app->faces[KUI_FACE_SYSTEM_ROUNDED] != NULL ? KUI_FACE_SYSTEM_ROUNDED
                                                              : (app->faces[8] != NULL ? 8 : 0);
    case 7: ensure_bundled_family(app, 7); return app->faces[KUI_FACE_DISPLAY] != NULL ? KUI_FACE_DISPLAY : 6;
    case KUI_FONT_FAMILY_SYSTEM_SERIF:
        /* Few apps draw it, so its file is read when the first text asks. */
        if (!app->serif_probed) {
            app->serif_probed = true;
            if (load_platform_system_face(app, KUI_FACE_SYSTEM_SERIF, KUI_DESIGN_SERIF) && app->face_sizes[0] > 0) set_size64(app, app->face_sizes[0]);
        }
        return app->faces[KUI_FACE_SYSTEM_SERIF] != NULL ? KUI_FACE_SYSTEM_SERIF : 7;
    case KUI_FONT_FAMILY_MATH:
        if (!app->math_probed) {
            app->math_probed = true;
            const char *path = kui_math_bundled_path();
            if (path == NULL) missing_font("NewCMMath-Regular.otf", family);
            else if (load_face_at(app, KUI_FACE_MATH, path) && app->face_sizes[0] > 0) set_size64(app, app->face_sizes[0]);
        }
        return app->faces[KUI_FACE_MATH] != NULL ? KUI_FACE_MATH : 0;
    default: return 0;
    }
}

/* Italic text takes the family's italic slot when one is loaded. Other text, and
 * families without an italic file, keep the upright face (sheared when italic). */
int kui_family_face_for(KuiAppRec *app, int family, int italic) {
    if (family == 0) family = app->default_family;
    if (italic) {
        if (family == 2 && app->faces[9] != NULL) return 9;
        if (family == 3 && app->faces[10] != NULL) return 10;
    }
    return kui_family_face(app, family);
}

/* Blink lays text out on device pixels: the primary font's ascent, descent
 * and line gap each round to a whole device pixel, so a line box's normal
 * height and its baseline depend on the device scale. Measured against
 * Chromium for twelve faces at 9-48px and DPR 1, 2 and 3. */
static double layout_density(KuiAppRec *app) {
    return app->render_scale >= 1.0 ? app->render_scale : 1.0;
}

static double device_round(KuiAppRec *app, double value) {
    double density = layout_density(app);
    return floor(value * density + 0.5) / density;
}

static void font_extents(KuiAppRec *app, double size, double *ascent, double *descent, double *gap) {
    if (set_size(app, size) && app->face_count > 0) {
        FT_Face face = primary_face(app);
        double scale = (double)size / face->units_per_EM;
        *ascent = device_round(app, face->ascender * scale);
        *descent = device_round(app, -face->descender * scale);
        *gap = device_round(app, (face->height - face->ascender + face->descender) * scale);
        return;
    }
    *ascent = size * 0.8;
    *descent = size * 0.2;
    *gap = size * 0.3;
}

/* A strut is the block's own font size and line-height: the least ascent above
 * and descent below the baseline that every line of its text has. A text node
 * sets its strut while it is measured, laid out or drawn. Zero is no strut. */
typedef struct TextStrut {
    double size;
    double line_height;
    const KuiTextSpan *spans;
    int span_count;
    int face;
} TextStrut;

/* A node's text binds its spans when it is laid out. Entering clears the binding, takes the node's
 * font, and leaving restores both, so neither reaches text that is drawn outside their node. */
static TextStrut text_strut_enter(KuiAppRec *app, const KuiNodeRec *node) {
    TextStrut saved = {app->text_strut_size, app->text_strut_line_height, app->text_spans, app->text_span_count,
                       app->text_face};
    app->text_face = kui_family_face_for(app, node->style.font_family, node->style.italic);
    app->text_strut_size = node->style.strut_size;
    app->text_strut_line_height = node->style.strut_line_height;
    app->text_spans = NULL;
    app->text_span_count = 0;
    return saved;
}

static void text_strut_leave(KuiAppRec *app, TextStrut saved) {
    app->text_strut_size = saved.size;
    app->text_strut_line_height = saved.line_height;
    app->text_spans = saved.spans;
    app->text_span_count = saved.span_count;
    app->text_face = saved.face;
}

static double run_line_height(KuiAppRec *app, double size) {
    if (app->text_line_height > 0.0) {
        /* Blink stores a line-height in 1/64 CSS px and truncates it: 11px x 1.45
         * is 15.9375, not 15.95. Truncating here keeps every later block where
         * Blink puts it, so an avatar does not snap a pixel away from its edge. */
        return floor(size * app->text_line_height * 64.0 + 1e-6) / 64.0;
    }
    double ascent, descent, gap;
    font_extents(app, size, &ascent, &descent, &gap);
    /* Opt-in pixel rounding follows the device pixel, where Blink's sum
     * already lands; whole CSS px would break DPR 2 (16.5px becomes 17). */
    double height = ascent + descent + gap;
    return app->round_line_height ? device_round(app, height) : height;
}

/* Baseline below the line box top: the ascent plus the half-leading, which
 * Blink floors to a device pixel. */
static double run_baseline_offset(KuiAppRec *app, double size) {
    double ascent, descent, gap, density = layout_density(app);
    font_extents(app, size, &ascent, &descent, &gap);
    return ascent + floor((run_line_height(app, size) - ascent - descent) * density * 0.5 + 1e-6) / density;
}

/* Above and below the baseline for a line of the run and its strut. Each side is
 * the larger of the run's and the strut's, so a line is never shorter than its strut. */
static void line_extents(KuiAppRec *app, double size, double *above, double *below) {
    double run_above = run_baseline_offset(app, size);
    double run_below = run_line_height(app, size) - run_above;
    double strut_size = app->text_strut_size;
    double saved_line_height = app->text_line_height;
    app->text_line_height = app->text_strut_line_height;
    double strut_above = run_baseline_offset(app, strut_size);
    double strut_below = run_line_height(app, strut_size) - strut_above;
    app->text_line_height = saved_line_height;
    *above = fmax(run_above, strut_above);
    *below = fmax(run_below, strut_below);
}

static double line_height(KuiAppRec *app, double size) {
    if (app->text_strut_size <= 0.0) return run_line_height(app, size);
    double above, below;
    line_extents(app, size, &above, &below);
    return above + below;
}

/* Baseline below the line box top. With a strut it is the strut-aware ascent. */
static double baseline_offset(KuiAppRec *app, double size) {
    if (app->text_strut_size <= 0.0) return run_baseline_offset(app, size);
    double above, below;
    line_extents(app, size, &above, &below);
    return above;
}

/* Line box height of a node's text for layout, from its own font and line-height. */
double kui_text_node_line_box(KuiAppRec *app, const KuiNodeRec *node) {
    double saved_line_height = app->text_line_height;
    app->text_line_height = node->style.line_height;
    TextStrut strut = text_strut_enter(app, node);
    double height = line_height(app, node->style.font_size);
    text_strut_leave(app, strut);
    app->text_line_height = saved_line_height;
    return height;
}

/* From the top of a node's first line box to its base line. */
double kui_text_node_baseline(KuiAppRec *app, const KuiNodeRec *node) {
    double saved_line_height = app->text_line_height;
    int saved_weight = app->text_font_weight;
    app->text_line_height = node->style.line_height;
    app->text_font_weight = node->style.font_weight;
    TextStrut strut = text_strut_enter(app, node);
    double baseline = baseline_offset(app, node->style.font_size);
    text_strut_leave(app, strut);
    app->text_line_height = saved_line_height;
    app->text_font_weight = saved_weight;
    return baseline;
}

static int fallback_index_for(uint32_t cp) {
    if ((cp >= 0x0590 && cp <= 0x05FF) || (cp >= 0xFB1D && cp <= 0xFB4F)) return 2;
    if ((cp >= 0x0600 && cp <= 0x06FF) || (cp >= 0x0750 && cp <= 0x077F) ||
        (cp >= 0x08A0 && cp <= 0x08FF) || (cp >= 0xFB50 && cp <= 0xFDFF) ||
        (cp >= 0xFE70 && cp <= 0xFEFF)) return 1;
    if (cp >= 0x0900 && cp <= 0x097F) return 3;
    if ((cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xAC00 && cp <= 0xD7AF) ||
        (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0x3040 && cp <= 0x30FF) ||
        (cp >= 0xFF00 && cp <= 0xFFEF)) return 4;
    return -1;
}

/* The system font the platform's text system picks for a codepoint no loaded face maps:
 * CoreText on Apple, the font Chromium's fallback reaches there too. Each distinct font loads
 * once into a system slot, and each codepoint's answer is cached. 0 means no system face. */
static int system_face_for(KuiAppRec *app, uint32_t cp, bool bold) {
    uint32_t key = cp << 1 | bold;
    size_t lo = 0, hi = app->system_fallback_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (app->system_fallback[mid].key < key) lo = mid + 1;
        else hi = mid;
    }
    if (lo < app->system_fallback_count && app->system_fallback[lo].key == key)
        return app->system_fallback[lo].face;
    int slot = 0;
    char path[1024] = "";
    char name[256] = "";
    int face_index = 0;
    if (kui_platform_fallback_face(cp, bold, path, sizeof(path), &face_index, name, sizeof(name))) {
        int free_slot = -1;
        for (int s = 0; s < KUI_SYSTEM_FACE_COUNT && slot == 0; s++) {
            int index = KUI_SYSTEM_FACE(s);
            if (app->faces[index] == NULL) {
                if (free_slot < 0) free_slot = s;
            } else if (strcmp(app->system_face_name[s], name) == 0) {
                slot = index;
            }
        }
        if (slot == 0 && free_slot >= 0 &&
            load_face_index_at(app, KUI_SYSTEM_FACE(free_slot), path, face_index)) {
            int index = KUI_SYSTEM_FACE(free_slot);
            FT_Set_Pixel_Sizes(app->faces[index], 0, 16);
            /* The file says how heavy it is, so a bold one is not made bolder. */
            const TT_OS2 *os2 = bold ? FT_Get_Sfnt_Table(app->faces[index], FT_SFNT_OS2) : NULL;
            app->face_declared_weight[index] = os2 != NULL && os2->usWeightClass > 400 ? os2->usWeightClass : 400;
            app->face_weights[index] = -1;
            app->face_sizes[index] = -1;
            snprintf(app->system_face_name[free_slot], sizeof(app->system_face_name[free_slot]), "%s", name);
            set_size64(app, app->face_sizes[0] > 0 ? app->face_sizes[0] : 16 * 64);
            slot = index;
        }
        if (slot != 0 && FT_Get_Char_Index(app->faces[slot], cp) == 0) slot = 0;
    }
    if (app->system_fallback_count == app->system_fallback_capacity) {
        size_t capacity = app->system_fallback_capacity ? app->system_fallback_capacity * 2 : 16;
        struct KuiFallbackEntry *grown = realloc(app->system_fallback, capacity * sizeof(*grown));
        if (!grown) return slot;
        app->system_fallback = grown;
        app->system_fallback_capacity = capacity;
    }
    struct KuiFallbackEntry *entries = app->system_fallback;
    memmove(entries + lo + 1, entries + lo, (app->system_fallback_count - lo) * sizeof(*entries));
    entries[lo] = (struct KuiFallbackEntry){key, slot};
    app->system_fallback_count++;
    return slot;
}

/* Codepoints whose default presentation is a colour emoji (Emoji_Presentation in Unicode's emoji-data.txt). A
 * text face can carry a monochrome stub for these; the colour face paints them as the platform does. */
bool kui_emoji_codepoint(uint32_t cp) {
    if (cp >= 0x1F000 && cp <= 0x1FAFF) return true;
    if (cp < 0x231A || cp > 0x2B55) return false;
    static const uint16_t ranges[][2] = {
        {0x231A, 0x231B}, {0x23E9, 0x23EC}, {0x23F0, 0x23F0}, {0x23F3, 0x23F3}, {0x25FD, 0x25FE}, {0x2614, 0x2615},
        {0x2648, 0x2653}, {0x267F, 0x267F}, {0x2693, 0x2693}, {0x26A1, 0x26A1}, {0x26AA, 0x26AB}, {0x26BD, 0x26BE},
        {0x26C4, 0x26C5}, {0x26CE, 0x26CE}, {0x26D4, 0x26D4}, {0x26EA, 0x26EA}, {0x26F2, 0x26F3}, {0x26F5, 0x26F5},
        {0x26FA, 0x26FA}, {0x26FD, 0x26FD}, {0x2705, 0x2705}, {0x270A, 0x270B}, {0x2728, 0x2728}, {0x274C, 0x274C},
        {0x274E, 0x274E}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2795, 0x2797}, {0x27B0, 0x27B0}, {0x27BF, 0x27BF},
        {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50}, {0x2B55, 0x2B55},
    };
    for (size_t i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++)
        if (cp >= ranges[i][0] && cp <= ranges[i][1]) return true;
    return false;
}

/* Bold text in a script that the app's own fonts do not have: the bold file of the same family, where the system
 * keeps one. A variable font carries its weights itself. */
static int heavier(KuiAppRec *app, int face, uint32_t cp) {
    FT_Face regular = app->faces[face];
    if (face == 0 || font_weight(app) < 600 || FT_HAS_MULTIPLE_MASTERS(regular) || FT_HAS_COLOR(regular)) return face;
    int bold = system_face_for(app, cp, true);
    if (bold == 0) return face;
    const char *family = app->faces[bold]->family_name;
    return family != NULL && regular->family_name != NULL && strcmp(family, regular->family_name) == 0 ? bold : face;
}

static int system_face(KuiAppRec *app, uint32_t cp) { return heavier(app, system_face_for(app, cp, false), cp); }

static int face_for_preferred(KuiAppRec *app, int preferred, uint32_t cp) {
    if (kui_emoji_codepoint(cp)) {
        int color = color_emoji_face(app);
        if (color > 0 && FT_Get_Char_Index(app->faces[color], cp) != 0) return color;
    }
    /* Bold monospace text takes Menlo Bold where it covers the codepoint. CSS matches a weight above
     * 500 to a bold face, and Menlo has one. */
    if (preferred == 6 && font_weight(app) >= 600 && app->faces[KUI_FACE_SANS_BOLD] != NULL &&
        FT_Get_Char_Index(app->faces[KUI_FACE_SANS_BOLD], cp) != 0)
        return KUI_FACE_SANS_BOLD;
    if (preferred == 15 && font_weight(app) > 500 && app->faces[KUI_FACE_MONO_BOLD] != NULL &&
        FT_Get_Char_Index(app->faces[KUI_FACE_MONO_BOLD], cp) != 0) {
        return KUI_FACE_MONO_BOLD;
    }
    if (preferred > 0 && preferred < app->face_count && app->faces[preferred] != NULL &&
        FT_Get_Char_Index(app->faces[preferred], cp) != 0) {
        return preferred;
    }
    if (app->faces[0] != NULL && FT_Get_Char_Index(app->faces[0], cp) != 0) {
        return 0;
    }
    /* system-ui uses the platform cascade before bundled script fallbacks.
     * Its CJK symbols may have advances smaller than one em. */
    if (preferred == 8 && fallback_index_for(cp) == 4) {
        int system = system_face(app, cp);
        if (system) return system;
    }
    int wanted = fallback_index_for(cp);
    if (wanted < 0) return system_face(app, cp);
    if (app->faces[wanted] == NULL) {
        const char *path = fallback_for(wanted);
        if (path != NULL && load_face_at(app, wanted, path)) {
            FT_Set_Pixel_Sizes(app->faces[wanted], 0, 16);
            app->face_weights[wanted] = -1;
            app->face_sizes[wanted] = -1;
            set_size64(app, app->face_sizes[0] > 0 ? app->face_sizes[0] : 16 * 64);
        }
    }
    if (app->faces[wanted] != NULL && FT_Get_Char_Index(app->faces[wanted], cp) != 0) {
        return heavier(app, wanted, cp);
    }
    return system_face(app, cp);
}
/* KUI_ATLAS_TRACE=1 logs every atlas growth, reset and dropped glyph to stderr. */
static bool atlas_trace(void) {
    static int on = -1;
    if (on < 0) on = getenv("KUI_ATLAS_TRACE") != NULL;
    return on == 1;
}

static void atlas_reset(KuiAppRec *app) {
    app->texture_epoch++;
    if (atlas_trace())
        fprintf(stderr, "atlas reset %dx%d glyphs=%d frame=%llu\n", app->atlas_width, app->atlas_height,
                app->glyph_count, (unsigned long long)app->frame);
    for (int i = 0; i < app->glyph_capacity; i++) {
        app->glyphs[i].used = false;
    }
    app->glyph_count = 0;
    if (app->atlas_pixels != NULL) {
        memset(app->atlas_pixels, 0, (size_t)app->atlas_width * (size_t)app->atlas_height * 4);
    }
    app->atlas_shelf_x = KUI_ATLAS_GAP;
    app->atlas_shelf_y = KUI_ATLAS_GAP;
    app->atlas_shelf_height = 0;
    atlas_staged_clear(app);
    /* Cached text quads hold atlas coordinates. */
    for (int i = 0; i < app->text_emit_capacity; i++) app->text_emit_cache[i].used = false;
    app->text_emit_count = 0;
}

/* Loads a @font-face file into a custom slot. The slot's old face goes, and so does every glyph
 * and cached text quad drawn from it. */
bool kui_text_font_load(KuiAppRec *app, int slot, const char *path, int weight, bool italic) {
    if (app == NULL || path == NULL || !app->ft_ready || slot < KUI_FONT_SLOT_FIRST ||
        slot >= KUI_FONT_SLOT_FIRST + KUI_FONT_SLOT_COUNT) {
        return false;
    }
    unload_face(app, slot);
    if (!load_face_index_at(app, slot, path, 0)) {
        fprintf(stderr, "kui: the font file %s did not open; its text uses the sans face\n", path);
        return false;
    }
    kui_math_font_path(slot, path);
    app->face_declared_weight[slot] = weight >= 1 && weight <= 1000 ? weight : 400;
    app->face_italic[slot] = italic;
    app->face_embolden[slot] = 0.0f;
    app->face_weights[slot] = -1;
    app->face_sizes[slot] = 0;
    atlas_reset(app);
    /* Measured widths were taken from the old face, and the cache keys on the slot, not the file. */
    for (int i = 0; i < app->measure_capacity; i++) app->measure_cache[i].used = false;
    paragraphs_drop(app, -1);
    return true;
}

/* A full atlas makes room between frames. From 1024x1024 on it first starts over at the same size:
 * most of what it holds belongs to screens that are gone, and a page through a long list would
 * otherwise grow it without end. It grows only when what is on screen filled it again soon after, one side at a
 * time, up to KUI_ATLAS_MAX. Below that size growing costs less than drawing the glyphs again. */
#define KUI_ATLAS_REUSE_FRAMES 600
bool kui_text_frame_begin(KuiAppRec *app) {
    if (app == NULL || !app->atlas_grow) return false;
    app->atlas_grow = false;
    /* The first colour glyph: the same atlas again, with room for colour. */
    bool recolor = app->atlas_wants_color && !app->atlas_colored;
    app->atlas_wants_color = false;
    if (recolor) app->atlas_colored = true;
    if (!recolor && app->atlas_width >= 1024 &&
        (app->atlas_reset_frame == 0 || app->frame > app->atlas_reset_frame + KUI_ATLAS_REUSE_FRAMES)) {
        app->atlas_reset_frame = app->frame > 0 ? app->frame : 1;
        atlas_reset(app);
        return true;
    }
    bool square = app->atlas_width == app->atlas_height;
    int width = recolor || (square && app->atlas_width >= 1024) ? app->atlas_width : app->atlas_width * 2;
    int height = square && !recolor ? app->atlas_height * 2 : app->atlas_height;
    unsigned char *pixels = NULL;
    if (app->gpu == NULL) {
        pixels = calloc((size_t)width * (size_t)height, 4);
        if (pixels == NULL) return false;
    }
    SDL_GPUTexture *texture = NULL;
    if (app->gpu != NULL) {
        texture = create_atlas_texture(app, width, height);
        if (texture == NULL) return false;
        if (app->atlas_texture != NULL) SDL_ReleaseGPUTexture(app->gpu, app->atlas_texture);
        app->atlas_texture = texture;
    }
    free(app->atlas_pixels);
    app->atlas_pixels = pixels;
    app->atlas_width = width;
    app->atlas_height = height;
    atlas_reset(app);
    return true;
}

/* Outline dilation that CoreText applies to glyphs it rasterizes with font
 * smoothing; Chromium on Apple platforms draws its grayscale text that way.
 * In device px, the total dilation is 0.0121 per device ppem (1.25 times
 * that vertically), capped at 0.6 px. Light ink on a dark backdrop gets a
 * further dilation, the mask Skia selects with its light-on-dark flag.
 * Neither depends on the face or weight. Measured against Chromium at DPR 1
 * and 2 from 12 to 96 CSS px. Elsewhere Chromium rasterizes undilated
 * outlines, and so does an iPhone or iPad, which has no font smoothing. */
#if defined(__APPLE__) && !TARGET_OS_IPHONE
#define KUI_STEM_DARKENING 1
#else
#define KUI_STEM_DARKENING 0
#endif

/* Chromium's white text on a dark backdrop carries 0.29 device px more
 * dilation than dark text, at DPR 1 and 2 and at every size. */
#define KUI_LIGHT_DILATION 0.29

/* The light level of a glyph drawn without font smoothing: its plain outline, whatever its colour. */
#define KUI_PLAIN_GLYPH 5

static void stem_darkening(double size, int light_level, double density, double *x, double *y) {
    if (!KUI_STEM_DARKENING || light_level == KUI_PLAIN_GLYPH) {
        *x = *y = 0.0;
        return;
    }
    double ppem = size * density;
    double light = KUI_LIGHT_DILATION * (light_level / 4.0);
    *x = (fmin(0.0121 * ppem, 0.6) + light) / density;
    *y = (fmin(0.0121 * 1.25 * ppem, 0.6) + light) / density;
}

/* Edge contrast fitted to Chromium on Apple platforms: an S-curve
 * a^p / (a^p + (1-a)^p) on the coverage mask. Light-on-dark masks are
 * steeper (p = 1.5) than dark ones (p = 1.1); both held at DPR 1 and 2 and
 * at every size tested. */
static double mask_contrast(int light_level) {
    if (!KUI_STEM_DARKENING || light_level == KUI_PLAIN_GLYPH) return 1.0;
    return light_level > 0 ? 1.5 : 1.1;
}

/* Skia's light-on-dark mask depends on text luminance, not just a threshold:
 * white reaches the full 0.29px dilation, mid greys only part of it. Return a
 * 0-4 level so the atlas keeps one mask per distinct strength. */
static int light_on_dark(uint32_t rgba) {
    if (!KUI_STEM_DARKENING || (rgba >> 24 & 0xFF) < 85 || (rgba >> 16 & 0xFF) < 86 ||
        (rgba >> 8 & 0xFF) < 86) {
        return 0;
    }
    double r = (rgba >> 24 & 0xFF) / 255.0;
    double g = (rgba >> 16 & 0xFF) / 255.0;
    double b = (rgba >> 8 & 0xFF) / 255.0;
    double luminance = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    int level = (int)llround(sqrt(fmax(luminance, 0.0)) * 4.0);
    return level < 1 ? 1 : level > 4 ? 4 : level;
}

static bool colored_glyph_bitmap(const unsigned char *platform_pixels, bool platform_grey, FT_GlyphSlot slot) {
    if (platform_pixels != NULL) return !platform_grey;
    return slot->bitmap.pixel_mode == FT_PIXEL_MODE_BGRA;
}

/* Coverage padded by `pad` on every side and blurred by a separable Gaussian. */
static unsigned char *blur_mask(const unsigned char *bitmap, int pitch, int w, int h, bool rgba,
                                double sigma, int pad) {
    int bw = w + 2 * pad, bh = h + 2 * pad;
    if (sigma <= 0.0 || bw <= 0 || bh <= 0 || pad > 256) return NULL;
    int radius = pad;
    float *kernel = malloc(sizeof(float) * (size_t)(2 * radius + 1));
    float *a = calloc((size_t)bw * (size_t)bh, sizeof(float));
    float *b = calloc((size_t)bw * (size_t)bh, sizeof(float));
    unsigned char *out = malloc((size_t)bw * (size_t)bh);
    if (kernel == NULL || a == NULL || b == NULL || out == NULL) {
        free(kernel); free(a); free(b); free(out);
        return NULL;
    }
    float total = 0.0f;
    for (int k = -radius; k <= radius; k++) {
        kernel[k + radius] = (float)exp(-0.5 * (k * k) / (sigma * sigma));
        total += kernel[k + radius];
    }
    for (int k = 0; k <= 2 * radius; k++) kernel[k] /= total;
    for (int row = 0; row < h; row++) {
        const unsigned char *source = pitch >= 0 ? bitmap + (size_t)row * (size_t)pitch
                                                 : bitmap + (size_t)(h - 1 - row) * (size_t)(-pitch);
        for (int col = 0; col < w; col++)
            a[(size_t)(row + pad) * (size_t)bw + (size_t)(col + pad)] =
                (rgba ? source[(size_t)col * 4 + 3] : source[col]) / 255.0f;
    }
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
            float sum = 0.0f;
            for (int k = -radius; k <= radius; k++) {
                int sx = x + k;
                if (sx >= 0 && sx < bw) sum += kernel[k + radius] * a[(size_t)y * (size_t)bw + (size_t)sx];
            }
            b[(size_t)y * (size_t)bw + (size_t)x] = sum;
        }
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
            float sum = 0.0f;
            for (int k = -radius; k <= radius; k++) {
                int sy = y + k;
                if (sy >= 0 && sy < bh) sum += kernel[k + radius] * b[(size_t)sy * (size_t)bw + (size_t)x];
            }
            float v = sum * 255.0f + 0.5f;
            out[(size_t)y * (size_t)bw + (size_t)x] = (unsigned char)(v > 255.0f ? 255.0f : v);
        }
    free(kernel); free(a); free(b);
    return out;
}

/* The pixel density a face rasterises at: the display's, times the boost a scaled-up box asks for
 * so its text is drawn at the size it is shown at rather than stretched. */
static double face_density(KuiAppRec *app, FT_Face face) {
    if (!FT_IS_SCALABLE(face)) return 1.0;
    double base = app->render_scale >= 1.0 ? app->render_scale : 1.0;
    return app->text_raster_boost > 1.0 ? base * app->text_raster_boost : base;
}

/* The density a glyph is kept under. A picture from a font has a scale of its own, so the screen's stands. */
static double glyph_key_density(KuiAppRec *app, FT_Face face) {
    if (!FT_IS_SCALABLE(face)) return app->render_scale >= 1.0 ? app->render_scale : 1.0;
    return face_density(app, face);
}

static KuiGlyph *glyph_find(KuiAppRec *app, int size, int face_index, unsigned int glyph_id, int phase,
                            int light, int italic) {
    double density = glyph_key_density(app, app->faces[face_index]);
    for (int i = 0; i < app->glyph_count; i++) {
        KuiGlyph *glyph = &app->glyphs[i];
        if (glyph->used && glyph->size == size && glyph->font_weight == font_weight(app) && glyph->face_index == face_index &&
            glyph->glyph_id == glyph_id && glyph->key_density == density && glyph->subpixel_x == phase &&
            glyph->light_level == light && glyph->italic == italic && glyph->blur_q == app->text_blur_q) {
            return glyph;
        }
    }
    return NULL;
}

static KuiGlyph *glyph_add(KuiAppRec *app, int size, int face_index, unsigned int glyph_id,
                           uint32_t codepoint, int phase, int light, int italic) {
    if (app->glyph_count >= app->glyph_capacity) {
        if (app->glyph_capacity >= 8192) {
            atlas_reset(app);
        } else {
            int next = app->glyph_capacity * 2;
            if (next > 8192) next = 8192;
            KuiGlyph *grown = realloc(app->glyphs, (size_t)next * sizeof(KuiGlyph));
            if (grown == NULL) return NULL;
            memset(grown + app->glyph_capacity, 0,
                   (size_t)(next - app->glyph_capacity) * sizeof(KuiGlyph));
            app->glyphs = grown;
            app->glyph_capacity = next;
        }
    }
    if (!set_size64(app, size) || face_index < 0 || face_index >= app->face_count) {
        return NULL;
    }
    FT_Face face = app->faces[face_index];
    /* Apple Color Emoji and other fixed-strike colour fonts carry their own bitmaps. A strike
     * that FreeType cannot decode falls back to the platform text system. */
    bool bitmap_color = FT_HAS_COLOR(face) && !FT_IS_SCALABLE(face);
    double density = bitmap_color && face->size != NULL
                         ? (double)face->size->metrics.y_ppem / (size / 64.0)
                         : face_density(app, face);
    unsigned char *platform_pixels = NULL;
    int platform_w = 0, platform_h = 0, platform_left = 0, platform_top = 0;
    /* A font that paints its colours with outlines. */
    bool painted = FT_HAS_COLOR(face) && !bitmap_color &&
                   kui_color_glyph(face, glyph_id, size / 64.0 * density, phase / 8.0, light > 0, &platform_pixels,
                                   &platform_w, &platform_h, &platform_left, &platform_top);
    bool loaded = FT_Load_Glyph(face, glyph_id, bitmap_color ? FT_LOAD_COLOR : FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) == 0;
    /* KUI_TEXT_PLATFORM=1 rasterizes every glyph with the platform text system, which matches the
     * browser's CoreText on macOS. The platform bitmap is coverage, kept in its alpha channel. */
    static int platform_text = -1;
    if (platform_text < 0) {
        const char *env = getenv("KUI_TEXT_PLATFORM");
        platform_text = env != NULL ? atoi(env) : 0;
    }
    bool platform_grey = false;
    if (painted) {
        if (!loaded) { free(platform_pixels); return NULL; }
    } else if (loaded && !bitmap_color && FT_IS_SCALABLE(face) && platform_text != 0 &&
        kui_platform_glyph_image(app->face_path[face_index], app->face_file_index[face_index],
                                 (int)llround((size / 64.0) * density * 64.0), glyph_id, phase,
                                 &platform_pixels, &platform_w, &platform_h, &platform_left,
                                 &platform_top)) {
        platform_grey = true;
    } else if (!loaded || (bitmap_color && (face->glyph->bitmap.width == 0 || face->glyph->bitmap.rows == 0))) {
        if (!bitmap_color || !kui_platform_glyph_image(app->face_path[face_index], app->face_file_index[face_index],
                                                       (int)llround((size / 64.0) * density * 64.0), glyph_id, phase,
                                                       &platform_pixels, &platform_w, &platform_h,
                                                       &platform_left, &platform_top))
            return NULL;
    }
    FT_GlyphSlot slot = face->glyph;
    /* A font with one large picture for every size, such as Noto Color Emoji on Linux, needs a small copy.
     * The renderer would skip most of its pixels. */
    double wanted = size / 64.0 * (app->render_scale >= 1.0 ? app->render_scale : 1.0);
    if (bitmap_color && platform_pixels == NULL && slot->bitmap.pixel_mode == FT_PIXEL_MODE_BGRA && slot->bitmap.pitch > 0 &&
        face->size->metrics.y_ppem >= 2.0 * wanted &&
        kui_color_strike(slot->bitmap.buffer, slot->bitmap.pitch, (int)slot->bitmap.width, (int)slot->bitmap.rows,
                         face->size->metrics.y_ppem / wanted, slot->bitmap_left, slot->bitmap_top, &platform_pixels,
                         &platform_w, &platform_h, &platform_left, &platform_top)) density = wanted / (size / 64.0);
    /* Apple draws an emoji larger than its em at small sizes, and a little below the baseline. */
    double box_x = 0.0, box_y = 0.0, box_w = 0.0, box_h = 0.0;
    double full_x = 0.0, full_y = 0.0, full_w = slot->bitmap.width, full_h = slot->bitmap.rows;
    const char *file = app->face_path[face_index];
    int file_index = app->face_file_index[face_index];
    bool boxed = bitmap_color && kui_platform_glyph_box(file, file_index, size, glyph_id, &box_x, &box_y, &box_w, &box_h) &&
                 box_w > 0.0 && box_h > 0.0;
    if (boxed && platform_pixels != NULL)
        boxed = kui_platform_glyph_box(file, file_index, (int)llround((size / 64.0) * density * 64.0), glyph_id,
                                       &full_x, &full_y, &full_w, &full_h);
    boxed = boxed && full_w > 0.0 && full_h > 0.0;
    if (boxed) density = full_w / box_w;
    if (slot->format == FT_GLYPH_FORMAT_OUTLINE) {
        double darken_x = 0.0, darken_y = 0.0;
        stem_darkening(size / 64.0, light, density, &darken_x, &darken_y);
        double synthetic = app->face_embolden[face_index] * (size / 64.0);
        FT_Pos sx = (FT_Pos)llround((synthetic + darken_x) * 64.0);
        FT_Pos sy = (FT_Pos)llround((synthetic + darken_y) * 64.0);
        if ((sx != 0 || sy != 0) && FT_Outline_EmboldenXY(&slot->outline, sx, sy) != 0) return NULL;
        /* EmboldenXY grows right and up; center the ink on the original
         * outline so advances and the pen position are unchanged. */
        FT_Outline_Translate(&slot->outline, -sx / 2, -sy / 2);
    }
    /* Real italic faces, slots 9 and 10 and any custom face declared italic, already carry oblique
     * outlines. */
    if (italic && !app->face_italic[face_index] && slot->format == FT_GLYPH_FORMAT_OUTLINE) {
        FT_Matrix shear = {(FT_Fixed)(1 << 16), (FT_Fixed)llround(0.21 * 65536.0), 0, (FT_Fixed)(1 << 16)};
        FT_Outline_Transform(&slot->outline, &shear);
    }
    if (slot->format == FT_GLYPH_FORMAT_OUTLINE && density != 1.0) {
        FT_Matrix scale = {(FT_Fixed)llround(density * 65536.0), 0, 0, (FT_Fixed)llround(density * 65536.0)};
        FT_Outline_Transform(&slot->outline, &scale);
    }
    /* x phases are eighths of a device px. */
    if (slot->format == FT_GLYPH_FORMAT_OUTLINE && phase != 0)
        FT_Outline_Translate(&slot->outline, phase * 8, 0);
    if (platform_pixels == NULL && FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL) != 0) return NULL;
    bool colored = platform_pixels != NULL || slot->bitmap.pixel_mode == FT_PIXEL_MODE_BGRA;
    bool platform_bitmap = platform_pixels != NULL;
    int gw = platform_pixels != NULL ? platform_w : (int)slot->bitmap.width;
    int gh = platform_pixels != NULL ? platform_h : (int)slot->bitmap.rows;
    int pitch = platform_pixels != NULL ? platform_w * 4 : slot->bitmap.pitch;
    const unsigned char *bitmap = platform_pixels != NULL ? platform_pixels : slot->bitmap.buffer;
    /* A text-shadow mask: blur the coverage once with a separable Gaussian (sigma = blur / 2, as
     * CSS defines it) into a buffer padded by three sigma, and cache it as its own glyph. The
     * shadow then draws as one textured quad per glyph, with no per-pixel taps. */
    unsigned char *blurred = NULL;
    int blur_pad = 0;
    if (app->text_blur_q > 0 && !(colored_glyph_bitmap(platform_pixels, platform_grey, slot))) {
        double sigma = app->text_blur_q / 8.0 * density;
        blur_pad = (int)ceil(3.0 * sigma);
        blurred = blur_mask(bitmap, pitch, gw, gh, platform_grey, sigma, blur_pad);
        if (blurred != NULL) {
            gw += 2 * blur_pad;
            gh += 2 * blur_pad;
            pitch = gw;
            bitmap = blurred;
            platform_grey = false;
            colored = false;
        } else {
            blur_pad = 0;
        }
    }
    if (colored && !app->atlas_colored && app->atlas_pixels == NULL) {
        app->atlas_wants_color = true;
        app->atlas_grow = true;
        free(platform_pixels);
        return NULL;
    }
    if (gw + 2 * KUI_ATLAS_GAP > app->atlas_width || gh + 2 * KUI_ATLAS_GAP > app->atlas_height) {
        if (atlas_trace()) fprintf(stderr, "atlas drop glyph %u: %dx%d exceeds %dx%d\n", glyph_id, gw, gh,
                                   app->atlas_width, app->atlas_height);
        free(platform_pixels);
        return NULL;
    }
    if (app->atlas_shelf_x + gw + KUI_ATLAS_GAP > app->atlas_width) {
        app->atlas_shelf_x = KUI_ATLAS_GAP;
        app->atlas_shelf_y += app->atlas_shelf_height + KUI_ATLAS_GAP;
        app->atlas_shelf_height = 0;
    }
    if (app->atlas_shelf_y + gh + KUI_ATLAS_GAP > app->atlas_height) {
        /* Quads already emitted this frame point into the atlas, so a full
         * atlas grows before the next frame and this glyph waits for it. */
        if (app->atlas_width < KUI_ATLAS_MAX || app->atlas_height < KUI_ATLAS_MAX) {
            if (atlas_trace() && !app->atlas_grow)
                fprintf(stderr, "atlas full %dx%d glyphs=%d, grows next pass\n", app->atlas_width,
                        app->atlas_height, app->glyph_count);
            app->atlas_grow = true;
            free(platform_pixels);
            return NULL;
        }
        atlas_reset(app);
    }
    int ax = app->atlas_shelf_x;
    int ay = app->atlas_shelf_y;
    static double gamma = -1.0;
    if (gamma < 0.0) {
        const char *env = getenv("KUI_TEXT_GAMMA");
        gamma = env != NULL ? atof(env) : 1.0;
        if (gamma <= 0.0) gamma = 1.0;
    }
    /* Coverage curve per glyph mask: the optional KUI_TEXT_GAMMA, then the
     * fitted mask curve (identity where it does not apply). */
    unsigned char curve[256];
    double contrast = mask_contrast(light);
    for (int i = 0; i < 256; i++) {
        double a = pow(i / 255.0, gamma);
        if (contrast != 1.0 && a > 0.0 && a < 1.0) {
            double rise = pow(a, contrast);
            a = rise / (rise + pow(1.0 - a, contrast));
        }
        curve[i] = (unsigned char)(255.0 * a + 0.5);
    }
    size_t stride = (size_t)app->atlas_width * 4;
    unsigned char *pixels = app->atlas_pixels != NULL ? app->atlas_pixels + (size_t)ay * stride + (size_t)ax * 4
                          : gw > 0 && gh > 0 ? atlas_stage(app, ax, ay, gw, gh, &stride) : NULL;
    if (pixels == NULL && gw > 0 && gh > 0) {
        free(platform_pixels);
        free(blurred);
        return NULL;
    }
    for (int row = 0; row < gh; row++) {
        const unsigned char *source = pitch >= 0
            ? bitmap + (size_t)row * (size_t)pitch
            : bitmap + (size_t)(gh - 1 - row) * (size_t)(-pitch);
        unsigned char *destination = pixels + (size_t)row * stride;
        if (app->atlas_pixels == NULL && !app->atlas_colored) {
            for (int col = 0; col < gw; col++)
                destination[col] = blurred != NULL ? source[col] : curve[source[col]];
            continue;
        }
        for (int col = 0; col < gw; col++) {
            unsigned char *pixel = destination + (size_t)col * 4;
            if (platform_grey) {
                pixel[0] = pixel[1] = pixel[2] = 255;
                pixel[3] = curve[source[(size_t)col * 4 + 3]];
            } else if (colored) {
                const unsigned char *bgra = source + (size_t)col * 4;
                unsigned int alpha = bgra[3];
                /* FreeType's BGRA is premultiplied; the renderer blends straight alpha. */
                pixel[0] = alpha ? (unsigned char)fmin(255.0, bgra[2] * 255.0 / alpha) : 255;
                pixel[1] = alpha ? (unsigned char)fmin(255.0, bgra[1] * 255.0 / alpha) : 255;
                pixel[2] = alpha ? (unsigned char)fmin(255.0, bgra[0] * 255.0 / alpha) : 255;
                pixel[3] = (unsigned char)alpha;
            } else {
                pixel[0] = pixel[1] = pixel[2] = 255;
                pixel[3] = blurred != NULL ? source[col] : curve[source[col]];
            }
        }
    }
    free(platform_pixels);
    free(blurred);
    app->atlas_shelf_x += gw + KUI_ATLAS_GAP;
    if (gh > app->atlas_shelf_height) {
        app->atlas_shelf_height = gh;
    }
    KuiGlyph *glyph = &app->glyphs[app->glyph_count++];
    glyph->used = true;
    glyph->size = size;
    glyph->raster_scale = density;
    glyph->key_density = glyph_key_density(app, face);
    glyph->subpixel_x = phase;
    glyph->light_level = (unsigned char)light;
    glyph->font_weight = font_weight(app);
    glyph->italic = (unsigned char)italic;
    glyph->face_index = face_index;
    glyph->glyph_id = glyph_id;
    glyph->codepoint = codepoint;
    glyph->width = gw;
    glyph->height = gh;
    glyph->colored = colored;
    glyph->bearing_x = platform_bitmap ? platform_left : slot->bitmap_left;
    glyph->bearing_y = platform_bitmap ? platform_top : slot->bitmap_top;
    if (boxed) {
        /* The platform's own picture has a margin around the box; a strike fills it. */
        int margin_x = platform_bitmap ? platform_left - (int)lround(full_x) : 0;
        int margin_y = platform_bitmap ? platform_top - (int)lround(full_y + full_h) : 0;
        glyph->bearing_x = (int)lround(box_x * density) + margin_x;
        glyph->bearing_y = (int)lround((box_y + box_h) * density) + margin_y;
    }
    glyph->bearing_x -= blur_pad;
    glyph->bearing_y += blur_pad;
    glyph->blur_q = blur_pad > 0 ? app->text_blur_q : 0;
    glyph->advance = (float)((double)slot->advance.x / 64.0);
    glyph->atlas_x = ax;
    glyph->atlas_y = ay;
    glyph->u0 = (float)ax / (float)app->atlas_width;
    glyph->v0 = (float)ay / (float)app->atlas_height;
    glyph->u1 = (float)(ax + gw) / (float)app->atlas_width;
    glyph->v1 = (float)(ay + gh) / (float)app->atlas_height;
    return glyph;
}

static KuiGlyph *glyph_get(KuiAppRec *app, int size, int face_index, unsigned int glyph_id,
                           uint32_t codepoint, int phase, uint32_t color) {
    int light = app->plain_glyphs ? KUI_PLAIN_GLYPH : light_on_dark(color);
    KuiGlyph *glyph = glyph_find(app, size, face_index, glyph_id, phase, light, app->text_italic);
    if (glyph == NULL) {
        glyph = glyph_add(app, size, face_index, glyph_id, codepoint, phase, light, app->text_italic);
        if (glyph == NULL && atlas_trace())
            fprintf(stderr, "atlas miss U+%04X glyph %u size %.2f face %d phase %d frame=%llu grow=%d\n",
                    codepoint, glyph_id, size / 64.0, face_index, phase, (unsigned long long)app->frame,
                    app->atlas_grow);
    }
    return glyph;
}

/* Resolve the complete paragraph before shaping a visual line. Byte offsets
 * stay in logical UTF-8 order; only the run traversal is reordered. */
typedef struct TextCluster {
    int start, end;
    double left, right;
    bool rtl;
} TextCluster;

/* The clusters live in the scratch memory of whoever asked for them. */
typedef struct TextGeometry {
    TextCluster *clusters;
    int count;
    double width;
} TextGeometry;

typedef struct TextRun {
    int start, end, face;
    hb_script_t script;
    FriBidiLevel level;
    int span, size64;
} TextRun;

/* The OpenType features that a node asks for. A set of them has a number, which text memory and measured
 * sizes compare instead of the words. */
#define KUI_FEATURES 16
#define KUI_FEATURE_SETS 256
typedef struct FeatureSet {
    char *words;
    int count;
    hb_feature_t features[KUI_FEATURES];
} FeatureSet;
static FeatureSet g_feature_sets[KUI_FEATURE_SETS];
static int g_feature_set_count;

/* The words are those of CSS, `"calt" 0, "ss01"`, or the shorter `calt=0, ss01`. */
int kui_font_features(const char *words) {
    if (words == NULL || words[0] == '\0') return 0;
    for (int i = 0; i < g_feature_set_count; i++) if (strcmp(g_feature_sets[i].words, words) == 0) return i + 1;
    if (g_feature_set_count == KUI_FEATURE_SETS) return 0;
    FeatureSet *set = &g_feature_sets[g_feature_set_count];
    set->words = strdup(words);
    if (set->words == NULL) return 0;
    set->count = 0;
    for (const char *at = words; *at != '\0' && set->count < KUI_FEATURES;) {
        size_t size = strcspn(at, ",");
        /* A word that names no feature is left out, as a browser would. */
        if (hb_feature_from_string(at, (int)size, &set->features[set->count])) set->count++;
        at += size + (at[size] == ',');
    }
    return ++g_feature_set_count;
}

int kui_text_features(const KuiStyle *style) { return style->font_features * 2 + (style->tabular_nums ? 1 : 0); }

static unsigned shape_features(const KuiAppRec *app, hb_feature_t *features) {
    unsigned count = 0;
    #define FEATURE(a, b, c, d, on) \
        (hb_feature_t){HB_TAG(a, b, c, d), on, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END}
    if (app->text_letter_spacing != 0.0) {
        features[count++] = FEATURE('l', 'i', 'g', 'a', 0);
        features[count++] = FEATURE('c', 'l', 'i', 'g', 0);
    }
    if ((app->text_features & 1) != 0) features[count++] = FEATURE('t', 'n', 'u', 'm', 1);
    #undef FEATURE
    int set = app->text_features / 2;
    if (set > 0) for (int i = 0; i < g_feature_sets[set - 1].count; i++) features[count++] = g_feature_sets[set - 1].features[i];
    return count;
}

/* Working memory for one text operation: blocks that never move, released in the order they were taken.
 * A caller marks where it starts and releases back to the mark. */
struct KuiScratchBlock {
    KuiScratchBlock *below;
    size_t size;
    size_t used;
};
#define KUI_SCRATCH_KEEP ((size_t)256 * 1024)

void *kui_scratch(KuiAppRec *app, size_t bytes) {
    bytes = (bytes + 15u) & ~(size_t)15u;
    KuiScratchBlock *top = app->scratch;
    size_t head = (sizeof(KuiScratchBlock) + 15u) & ~(size_t)15u;
    if (top == NULL || top->size - top->used < bytes) {
        size_t size = top != NULL ? top->size * 2 : app->scratch_size > 0 ? app->scratch_size : 16 * 1024;
        if (size > KUI_SCRATCH_KEEP) size = KUI_SCRATCH_KEEP;
        if (size < bytes) size = bytes;
        KuiScratchBlock *block = malloc(head + size);
        if (block == NULL) return NULL;
        *block = (KuiScratchBlock){.below = top, .size = size, .used = 0};
        app->scratch = top = block;
    }
    void *at = (char *)top + head + top->used;
    top->used += bytes;
    return at;
}

KuiScratchMark kui_scratch_mark(const KuiAppRec *app) {
    return (KuiScratchMark){app->scratch, app->scratch != NULL ? app->scratch->used : 0};
}

void kui_scratch_release(KuiAppRec *app, KuiScratchMark mark) {
    while (app->scratch != mark.block) {
        KuiScratchBlock *top = app->scratch;
        /* The bottom block stays for the next text. A longer one is made at the size this text needed. */
        if (mark.block == NULL && top->below == NULL && top->size <= KUI_SCRATCH_KEEP && top->size >= app->scratch_size) {
            app->scratch_size = top->size;
            top->used = 0;
            return;
        }
        if (top->size <= KUI_SCRATCH_KEEP && top->size > app->scratch_size) app->scratch_size = top->size;
        app->scratch = top->below;
        free(top);
    }
    if (app->scratch != NULL) app->scratch->used = mark.used;
}

void kui_scratch_free(KuiAppRec *app) {
    while (app->scratch != NULL) {
        KuiScratchBlock *top = app->scratch;
        app->scratch = top->below;
        free(top);
    }
    app->scratch_size = 0;
}

static double tab_width(KuiAppRec *app, double size) {
    double space = kui_text_caret_offset(app, " ", size, 1);
    if (space > 0.0) return space * 8.0;
    return fmax(1.0, size * 0.5) * 8.0;
}

static float color_component(uint32_t rgba, int shift);

/* Inline spans. The node's spans are normalized into the text being shaped: a span covers the
 * glyphs whose offsets it contains, its horizontal padding and border move the glyphs after its
 * start, and its box is painted behind them. A span that began before the shaped range, or runs
 * past its end, takes no inset on that side, as a CSS inline box wrapped across lines does not. */
static int span_at(const KuiAppRec *app, int offset) {
    for (int i = 0; i < app->text_span_count; i++) {
        if (offset >= app->text_spans[i].start && offset < app->text_spans[i].end) return i;
    }
    return -1;
}

/* A span's italic flag takes the italic face of its family. A span without a family keeps the
 * node's face. */
static int span_face(KuiAppRec *app, int span) {
    const KuiTextSpan *s = &app->text_spans[span];
    if (s->family < 0) return app->text_face;
    return kui_family_face_for(app, s->family, (app->text_italic != 0) || (s->flags & KUI_SPAN_ITALIC) != 0);
}

static int span_size64(const KuiAppRec *app, int span, double size) {
    if (span >= 0 && app->text_spans[span].font_size > 0.0)
        return (int)llround(app->text_spans[span].font_size * 64.0);
    return (int)llround(size * 64.0);
}

static double span_inset(const KuiTextSpan *span) {
    return span->pad_x + span->border;
}

/* Ascent and descent of a face at a 26.6 size: the content area an inline box paints. */
static void face_extents64(KuiAppRec *app, int face, int size64, double *ascent, double *descent) {
    FT_Face font = face >= 0 && face < app->face_count ? app->faces[face] : NULL;
    if (font == NULL || font->units_per_EM <= 0) {
        *ascent = size64 / 64.0 * 0.8;
        *descent = size64 / 64.0 * 0.2;
        return;
    }
    double scale = (size64 / 64.0) / font->units_per_EM;
    *ascent = device_round(app, font->ascender * scale);
    *descent = device_round(app, -font->descender * scale);
}

/* Underline and strikethrough from the face's own metrics: where each rule's centre sits (positive
 * below the baseline) and how thick it is, in px. A face without an OS/2 strikeout entry strikes
 * 0.3 em above the baseline. */
static void decoration_metrics(KuiAppRec *app, int face, int size64, double *under_centre, double *under_thick,
                               double *strike_centre, double *strike_thick) {
    FT_Face font = face >= 0 && face < app->face_count ? app->faces[face] : NULL;
    double em = size64 / 64.0;
    double scale = font != NULL && font->units_per_EM > 0 ? em / font->units_per_EM : em / 1000.0;
    double thick = font != NULL && font->underline_thickness > 0 ? font->underline_thickness * scale : em * 0.07;
    *under_centre = font != NULL && font->underline_position != 0 ? -font->underline_position * scale : em * 0.1;
    *under_thick = thick > 1.0 ? thick : 1.0;
    *strike_centre = -0.3 * em;
    *strike_thick = *under_thick;
    TT_OS2 *os2 = font != NULL ? (TT_OS2 *)FT_Get_Sfnt_Table(font, FT_SFNT_OS2) : NULL;
    if (os2 != NULL && os2->yStrikeoutSize > 0) {
        *strike_centre = -os2->yStrikeoutPosition * scale;
        double strike = os2->yStrikeoutSize * scale;
        *strike_thick = strike > 1.0 ? strike : 1.0;
    }
}

/* A solid rule quad, for an underline or strikethrough. The vertex stage shrinks a kind 0 quad by
 * its pad, so the quad grows by the same one pixel a box does and the rule still covers
 * [top, bottom). */
static void rule_quad(KuiQuad *quad, double x0, double x1, double top, double bottom, uint32_t color) {
    memset(quad, 0, sizeof(*quad));
    quad->x = (float)(x0 - 1.0);
    quad->y = (float)(top - 1.0);
    quad->w = (float)(x1 - x0 + 2.0);
    quad->h = (float)(bottom - top + 2.0);
    quad->points[4] = 1.0f;
    quad->points[5] = 1.0f;
    for (int c = 0; c < 4; c++) {
        quad->color[c] = color_component(color, 24 - c * 8);
        quad->color2[c] = quad->color[c];
    }
    quad->kind = 0;
}

/* Records the box of a span over [left, right) of the line, with its vertical padding and border.
 * Underline and strikethrough cover the glyphs from text_left to text_right, so the padding stays
 * clear of them. */
static void span_box(KuiAppRec *app, int span, double left, double right, double text_left, double text_right,
                     int face, int size64, double baseline, uint32_t color) {
    if (app->text_span_box_count >= KUI_TEXT_SPAN_BOX_CAP || right <= left) return;
    const KuiTextSpan *s = &app->text_spans[span];
    double ascent, descent;
    face_extents64(app, face, size64, &ascent, &descent);
    double outset = s->pad_y + s->border;
    KuiTextSpanBox *box = &app->text_span_boxes[app->text_span_box_count++];
    box->span = span;
    box->x0 = device_round(app, left);
    box->x1 = device_round(app, right);
    box->top = device_round(app, baseline - ascent - outset);
    box->bottom = device_round(app, baseline + descent + outset);
    box->color = color;
    box->text_x0 = device_round(app, text_left);
    box->text_x1 = device_round(app, text_right);
    box->underline = (s->flags & KUI_SPAN_UNDERLINE) != 0;
    box->strike = (s->flags & KUI_SPAN_STRIKE) != 0;
    if (box->underline || box->strike) {
        double under_centre, under_thick, strike_centre, strike_thick;
        decoration_metrics(app, face, size64, &under_centre, &under_thick, &strike_centre, &strike_thick);
        box->under_top = device_round(app, baseline + under_centre - under_thick / 2.0);
        box->under_bottom = device_round(app, baseline + under_centre + under_thick / 2.0);
        if (box->under_bottom <= box->under_top) box->under_bottom = box->under_top + 1.0;
        box->strike_top = device_round(app, baseline + strike_centre - strike_thick / 2.0);
        box->strike_bottom = device_round(app, baseline + strike_centre + strike_thick / 2.0);
        if (box->strike_bottom <= box->strike_top) box->strike_bottom = box->strike_top + 1.0;
    }
}

/* Apple's fonts have no place for some marks, such as a stress mark on a Russian vowel, and CoreText finds one: over
 * the middle of the letter, or under it, a tenth of the size away. `ink` is that of the letter and the marks before
 * this one, and `back` how far the pen has gone since the letter. False for a mark without ink. */
static bool place_mark(hb_font_t *font, hb_codepoint_t glyph, int size64, hb_position_t back, hb_glyph_extents_t *ink,
                       hb_glyph_position_t *at) {
    hb_glyph_extents_t mark;
    if (!hb_font_get_glyph_extents(font, glyph, &mark) || mark.width == 0 || mark.height == 0 || ink->width == 0) return false;
    hb_position_t gap = size64 / 10, top = ink->y_bearing, bottom = ink->y_bearing + ink->height;
    at->x_offset = ink->x_bearing + ink->width / 2 - mark.x_bearing - mark.width / 2 - back;
    if (mark.y_bearing + mark.height / 2 > (top + bottom) / 2) {
        at->y_offset = top + gap - (mark.y_bearing + mark.height);
        top = mark.y_bearing + at->y_offset;
    } else {
        at->y_offset = bottom - gap - mark.y_bearing;
        bottom = mark.y_bearing + mark.height + at->y_offset;
    }
    ink->y_bearing = top;
    ink->height = bottom - top;
    return true;
}

/* On Apple the platform faces (8, 15, 16 and the rounded face) take their advances from CoreText,
 * as Chromium's macOS layout does. CoreText adds a size-dependent tracking term that the font's own
 * advances lack.
 * The shaper's kerning stays: it is the part of each advance that differs from the glyph's
 * nominal advance and from the tracking of the shaper itself, which the platform's advances replace. A zero advance (a mark the shaper gave none) stays zero, and the mark keeps its
 * place on the letter before it, whose advance the mark's offset counts back from. */
static void apply_platform_advances(KuiAppRec *app, int face, int size64, const hb_glyph_info_t *info,
                                    hb_glyph_position_t *pos, int count) {
    /* Face 8 is the platform UI face, faces 15 and 16 the platform monospace faces, and the rounded
     * face the platform rounded UI face. kui_text_init_fonts loads them all. Apple widens small emoji,
     * so theirs come from the platform too. */
    if (!platform_spaced(face) || app->face_path[face][0] == '\0') {
        return;
    }
    hb_font_t *font = (hb_font_t *)app->hb_fonts[face];
    /* HarfBuzz gives the widths of a fixed picture in the picture's pixels. */
    FT_Face ft = app->faces[face];
    double strike = !FT_IS_SCALABLE(ft) && ft->size && ft->size->metrics.y_ppem ? size64 / (64.0 * ft->size->metrics.y_ppem) : 1.0;
    hb_position_t tracked = (hb_position_t)lround(app->face_tracking[face] * size64);
    enum { PART = 512 };
    int letter = -1;
    hb_position_t wider = 0;
    hb_glyph_extents_t ink = {0};
    for (int from = 0; from < count; from += PART) {
        uint32_t glyphs[PART];
        double advances[PART];
        int part = count - from < PART ? count - from : PART;
        for (int g = 0; g < part; g++) glyphs[g] = info[from + g].codepoint;
        if (!kui_platform_glyph_advances(app->face_path[face], app->face_file_index[face], size64, font_weight(app),
                                         glyphs, part, advances)) {
            return;
        }
        for (int g = 0; g < part; g++) {
            hb_glyph_position_t *at = &pos[from + g];
            if (at->x_advance == 0) {
                if (letter < 0 || info[letter].cluster != info[from + g].cluster) continue;
                if (letter == from + g - 1 && !hb_font_get_glyph_extents(font, info[letter].codepoint, &ink)) ink.width = 0;
                if (at->x_offset != 0 || at->y_offset != 0 || !place_mark(font, glyphs[g], size64, pos[letter].x_advance, &ink, at))
                    at->x_offset -= wider;
                continue;
            }
            hb_position_t nominal = (hb_position_t)lround(hb_font_get_glyph_h_advance(font, glyphs[g]) * strike);
            letter = from + g;
            wider = (hb_position_t)lround(advances[g] * 64.0) - nominal - tracked;
            at->x_advance += wider;
        }
    }
}

/* Where one shaped left-to-right text can be cut, by byte offset. At a cut, shaping each side by
 * itself gives the glyphs and advances of the whole, so a line's width is a difference of pens. */
typedef struct {
    double *pen;
    int *scripted; /* characters before the offset that have a script of their own */
    bool *cut;
    bool one_script;
    bool exact; /* pens are sums of 1/64ths, which a double holds without rounding */
    bool valid;
} TextCuts;

/* Punctuation takes the script around it, so a character with its own script anchors the rest. */
static bool own_script(hb_script_t script) {
    return script != HB_SCRIPT_COMMON && script != HB_SCRIPT_INHERITED;
}

static bool needs_bidi(FriBidiCharType type) {
    return FRIBIDI_IS_RTL(type) || FRIBIDI_IS_ARABIC(type) || FRIBIDI_IS_EXPLICIT(type) || FRIBIDI_IS_ISOLATE(type);
}

/* The bytes at `at` that end a paragraph, reading backwards: 0 when none do. */
static int separator_before(const char *text, int at) {
    unsigned char c = (unsigned char)text[at - 1];
    if (c == '\n' || c == '\r' || (c >= 0x1C && c <= 0x1E)) return 1;
    if (c == 0x85 && at >= 2 && (unsigned char)text[at - 2] == 0xC2) return 2;
    if (c == 0xA9 && at >= 3 && (unsigned char)text[at - 2] == 0x80 && (unsigned char)text[at - 3] == 0xE2) return 3;
    return 0;
}

static int previous_utf8_offset(const char *text, int offset, int floor) {
    if (offset <= floor) return floor;
    offset--;
    while (offset > floor && ((unsigned char)text[offset] & 0xC0) == 0x80) offset--;
    return offset;
}

/* A paragraph longer than this is analysed around the line being shaped instead of whole. */
#define KUI_WHOLE_PARAGRAPH 2048

/* The part of the text that decides how text[start, end) is shaped: its paragraphs with the separator
 * before them. In a long paragraph without right-to-left text it narrows to the characters that give
 * the line its scripts and its joining context. */
static void shaping_window(KuiAppRec *app, const char *text, int start, int end, int *from, int *to) {
    int low = start, high = end;
    KuiPlainParagraph *plain = &app->text_plain;
    if (plain->text == text && start >= plain->from && end <= plain->to) {
        low = plain->from;
        high = plain->to;
    } else {
        while (low > 0) {
            int separator = separator_before(text, low);
            low -= separator > 0 ? separator : 1;
            if (separator > 0) break;
        }
        while (text[high] != '\0' && separator_before(text, high + 1) == 0) high++;
        if (text[high] != '\0') high++;
        *from = low;
        *to = high;
        if (high - low <= KUI_WHOLE_PARAGRAPH) return;
        /* Every character that needs reordering starts with a byte from 0xD6 on. */
        for (int i = low; i < high; i++) {
            if ((unsigned char)text[i] < 0xD6) continue;
            const char *cursor = text + i;
            if (needs_bidi(fribidi_get_bidi_type((FriBidiChar)next_codepoint(&cursor)))) return;
        }
        /* The lines of one drawing share the answer. */
        if (app->text_drawing) *plain = (KuiPlainParagraph){text, low, high};
    }
    hb_unicode_funcs_t *unicode = hb_unicode_funcs_get_default();
    int left = start, right = end;
    while (left > low) {
        left = previous_utf8_offset(text, left, low);
        const char *cursor = text + left;
        if (own_script(hb_unicode_script(unicode, next_codepoint(&cursor)))) break;
    }
    for (int i = 0; i < 8; i++) left = previous_utf8_offset(text, left, low);
    while (right < high) {
        const char *cursor = text + right;
        uint32_t cp = next_codepoint(&cursor);
        right = (int)(cursor - text);
        if (own_script(hb_unicode_script(unicode, cp))) break;
    }
    for (int i = 0; i < 8 && right < high; i++) {
        const char *cursor = text + right;
        next_codepoint(&cursor);
        right = (int)(cursor - text);
    }
    *from = left;
    *to = right < high ? right : high;
}

/* Shapes text[start, end). Writes quads to `out`, clusters to `geometry`, the advance to `width` and
 * the places a line can end to `cuts`; each may be NULL. */
typedef struct KuiOutlineSink {
    KuiTextOutline *out;
    int capacity;
    float scale; /* user units for each point the text was shaped at */
    double origin_x, origin_y, shear;
    float last[2];
} KuiOutlineSink;

static void sink_put(KuiOutlineSink *sink, int op, const FT_Vector *points, double unit, int count) {
    KuiTextOutline *out = sink->out;
    if (out->count + 8 > sink->capacity) {
        int capacity = sink->capacity ? sink->capacity * 2 : 1024;
        float *grown = realloc(out->points, (size_t)capacity * sizeof(float));
        if (grown == NULL) return;
        out->points = grown;
        sink->capacity = capacity;
    }
    out->points[out->count++] = (float)op;
    out->points[out->count++] = (float)out->letters;
    for (int i = 0; i < count; i++) {
        double x = points[i].x * unit, y = points[i].y * unit;
        sink->last[0] = (float)((sink->origin_x + x + y * sink->shear) * sink->scale);
        sink->last[1] = (float)((sink->origin_y - y) * sink->scale);
        out->points[out->count++] = sink->last[0];
        out->points[out->count++] = sink->last[1];
    }
}

/* Takes a glyph's outline in font units, so the letters keep their exact shape at any size. */
static void sink_glyph(KuiAppRec *app, int face_index, unsigned int glyph_id, int size64, double x, double y) {
    KuiOutlineSink *sink = app->text_sink;
    FT_Face face = app->faces[face_index];
    if (!FT_IS_SCALABLE(face) || face->units_per_EM <= 0 ||
        FT_Load_Glyph(face, glyph_id, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0 ||
        face->glyph->format != FT_GLYPH_FORMAT_OUTLINE) return;
    FT_Outline *outline = &face->glyph->outline;
    FT_Pos bold = (FT_Pos)llround(app->face_embolden[face_index] * face->units_per_EM);
    if (bold != 0) {
        FT_Outline_Embolden(outline, bold);
        FT_Outline_Translate(outline, -bold / 2, -bold / 2);
    }
    sink->origin_x = x;
    sink->origin_y = y;
    sink->shear = app->text_italic && !app->face_italic[face_index] ? 0.21 : 0.0;
    double unit = size64 / 64.0 / face->units_per_EM;
    int first = 0;
    for (int c = 0; c < outline->n_contours; c++) {
        int n = outline->contours[c] - first + 1;
        const FT_Vector *p = &outline->points[first];
        const unsigned char *tags = (const unsigned char *)&outline->tags[first];
        first += n;
        if (n < 2) continue;
        /* Start on a point of the curve; two control points in a row have one half way between them. */
        #define ON(i) (FT_CURVE_TAG(tags[(i) % n]) == FT_CURVE_TAG_ON)
        #define AT(i) p[(i) % n]
        #define HALF(a, b) (FT_Vector){((a).x + (b).x) / 2, ((a).y + (b).y) / 2}
        int begin = 0;
        while (begin < n && !ON(begin)) begin++;
        FT_Vector here = begin < n ? AT(begin) : HALF(AT(0), AT(n - 1));
        if (begin == n) begin = -1;
        sink_put(sink, KUI_OUTLINE_MOVE, &here, unit, 1);
        for (int i = begin + 1, left = begin < 0 ? n : n - 1; left >= 0; ) {
            if (left == 0) break; /* the caller closes the contour */
            if (ON(i)) {
                here = AT(i);
                sink_put(sink, KUI_OUTLINE_LINE, &here, unit, 1);
                i++, left--;
            } else if (FT_CURVE_TAG(tags[i % n]) == FT_CURVE_TAG_CUBIC) {
                FT_Vector curve[3] = {AT(i), AT(i + 1), AT(i + 2)};
                sink_put(sink, KUI_OUTLINE_CURVE, curve, unit, 3);
                here = curve[2];
                i += 3, left = left > 3 ? left - 3 : 0;
            } else {
                FT_Vector control = AT(i), next = ON(i + 1) ? AT(i + 1) : HALF(control, AT(i + 1));
                /* The same curve with two handles. Thirds of a font unit are too fine for whole numbers. */
                FT_Vector curve[3] = {{(here.x + 2 * control.x) * 64 / 3, (here.y + 2 * control.y) * 64 / 3},
                                      {(next.x + 2 * control.x) * 64 / 3, (next.y + 2 * control.y) * 64 / 3},
                                      {next.x * 64, next.y * 64}};
                sink_put(sink, KUI_OUTLINE_CURVE, curve, unit / 64.0, 3);
                here = next;
                int used = ON(i + 1) ? 2 : 1;
                i += used, left = left > used ? left - used : 0;
            }
        }
        #undef ON
        #undef AT
        #undef HALF
    }
}

static int shape_text(KuiAppRec *app, const char *text, int start, int end, double size,
                      double x, double y, uint32_t color, KuiQuad *out, int capacity,
                      TextGeometry *geometry, TextCuts *cuts, double *width) {
    if (geometry != NULL) {
        geometry->count = 0;
        geometry->width = 0.0;
    }
    if (width != NULL) *width = 0.0;
    app->text_span_box_count = 0;
    if (start >= end || !set_size(app, size)) return 0;
    /* Offsets below stay offsets into `text`; `base` is where the part read here starts. */
    int base, length;
    shaping_window(app, text, start, end, &base, &length);
    size_t room = (size_t)(length - base) + 1;
    if (geometry != NULL) {
        geometry->clusters = kui_scratch(app, room * sizeof(TextCluster));
        if (geometry->clusters == NULL) return 0;
    }
    KuiScratchMark mark = kui_scratch_mark(app);
    int produced = 0;
    typedef struct {
        FriBidiChar character;
        int offset, face, run, span;
        hb_script_t script;
        bool joined;
    } TextChar;
    TextChar *items = kui_scratch(app, room * sizeof(*items));
    FriBidiChar *chars = kui_scratch(app, room * sizeof(*chars));
    FriBidiCharType *types = kui_scratch(app, room * sizeof(*types));
    FriBidiBracketType *brackets = kui_scratch(app, room * sizeof(*brackets));
    FriBidiLevel *levels = kui_scratch(app, room * sizeof(*levels));
    FriBidiStrIndex *visual = kui_scratch(app, room * sizeof(*visual));
    char *normalized = kui_scratch(app, room);
    char *graphemes = geometry != NULL ? kui_scratch(app, room) : normalized;
    if (items == NULL || chars == NULL || types == NULL || brackets == NULL || levels == NULL ||
        visual == NULL || normalized == NULL || graphemes == NULL) goto done;
    if (geometry != NULL)
        set_graphemebreaks_utf8((const utf8_t *)text + base, (size_t)(length - base), NULL, graphemes);
    memcpy(normalized, text + base, room - 1);
    normalized[room - 1] = '\0';
    for (int i = 0; i < length - base; i++) if (normalized[i] == '\t') normalized[i] = ' ';
    int count = 0, first = 0, last = 0;
    if (cuts != NULL) {
        memset(cuts->cut, 0, (size_t)length + 1);
        /* An offset inside a ligature has no pen of its own. */
        for (int i = 0; i <= length; i++) cuts->pen[i] = NAN;
        cuts->one_script = true;
    }
    int scripted = 0;
    hb_script_t only_script = HB_SCRIPT_COMMON;
    const char *cursor = text + base;
    while (cursor < text + length) {
        items[count].offset = (int)(cursor - text);
        chars[count] = next_codepoint(&cursor);
        items[count].span = span_at(app, items[count].offset);
        /* Mono bold is chosen by weight, so a span's own weight decides it. */
        int node_weight = app->text_font_weight;
        if (items[count].span >= 0 && app->text_spans[items[count].span].weight > 0)
            app->text_font_weight = app->text_spans[items[count].span].weight;
        items[count].face = face_for_preferred(app,
            items[count].span >= 0 ? span_face(app, items[count].span) : app->text_face, chars[count]);
        app->text_font_weight = node_weight;
        items[count].script = hb_unicode_script(hb_unicode_funcs_get_default(), chars[count]);
        if (cuts != NULL) {
            cuts->scripted[items[count].offset] = scripted;
            if (own_script(items[count].script)) {
                if (scripted++ > 0 && items[count].script != only_script) cuts->one_script = false;
                only_script = items[count].script;
            }
        }
        visual[count] = count;
        levels[count] = 0;
        if (items[count].offset < start) first++;
        if (items[count].offset < end) last++;
        count++;
    }
    items[count].offset = length;
    if (first >= last) goto done;
    fribidi_get_bidi_types(chars, count, types);
    /* Without a right-to-left character or a direction control, every level is 0 in reading order. */
    bool bidi = false;
    for (int i = 0; i < count && !bidi; i++) bidi = needs_bidi(types[i]);
    if (bidi) fribidi_get_bracket_types(chars, count, types, brackets);
    for (int paragraph = 0; bidi && paragraph < count;) {
        int limit = paragraph;
        while (limit < count && types[limit] != FRIBIDI_TYPE_BS) limit++;
        FriBidiParType direction = FRIBIDI_PAR_ON;
        if (limit > paragraph) {
            if (!fribidi_get_par_embedding_levels_ex(types + paragraph, brackets + paragraph,
                    limit - paragraph, &direction, levels + paragraph)) goto done;
            int from = first > paragraph ? first : paragraph;
            int to = last < limit ? last : limit;
            if (from < to && !fribidi_reorder_line(0, types + paragraph, to - from,
                    from - paragraph, direction, levels + paragraph, NULL, visual + paragraph)) goto done;
        }
        paragraph = limit + 1;
    }
    /* Common and inherited characters take the neighboring script. Keep marks
     * and join controls with their base font whenever that font supports them. */
    hb_script_t previous = HB_SCRIPT_COMMON;
    for (int i = 0; i < count; i++) {
        bool inherited = items[i].script == HB_SCRIPT_INHERITED;
        if (items[i].script == HB_SCRIPT_COMMON || inherited) items[i].script = previous;
        else previous = items[i].script;
        /* U+FE0F asks for the colour form of the symbol before it, such as a red heart, and a skin tone has no other. */
        bool toned = chars[i] >= 0x1F3FB && chars[i] <= 0x1F3FF;
        int color = i > 0 && (chars[i] == 0xFE0F || toned) ? color_emoji_face(app) : -1;
        if (color > 0 && FT_Get_Char_Index(app->faces[color], chars[i - 1]) != 0) items[i - 1].face = color;
        /* A selector and a joiner have no picture, so a font may leave them out and still use them. */
        bool unseen = chars[i] == 0x200C || chars[i] == 0x200D || chars[i] == 0xFE0F;
        if (i > 0 && (inherited || unseen) &&
            (unseen || FT_Get_Char_Index(app->faces[items[i - 1].face], chars[i]) != 0)) items[i].face = items[i - 1].face;
        /* These change or follow the character before them, so no line starts here. */
        items[i].joined = inherited || (toned && i > 0 && items[i - 1].face == items[i].face) || chars[i] == 0xFE0F || chars[i] == 0x200C || chars[i] == 0x200D;
        if (types[i] == FRIBIDI_TYPE_BS) previous = HB_SCRIPT_COMMON;
    }
    hb_script_t following = HB_SCRIPT_COMMON;
    for (int i = count - 1; i >= 0; i--) {
        if (items[i].script == HB_SCRIPT_COMMON) items[i].script = following;
        else following = items[i].script;
        if (types[i] == FRIBIDI_TYPE_BS) following = HB_SCRIPT_COMMON;
    }
    TextRun *runs = kui_scratch(app, (size_t)(last - first) * sizeof(*runs));
    if (runs == NULL) goto done;
    int run_count = 0;
    for (int i = first; i < last; i++) {
        if (i == first || items[i].face != items[i - 1].face || items[i].script != items[i - 1].script ||
            levels[i] != levels[i - 1] || items[i].span != items[i - 1].span) {
            runs[run_count++] = (TextRun){items[i].offset, items[i + 1].offset, items[i].face, items[i].script, levels[i],
                                          items[i].span, span_size64(app, items[i].span, size)};
        } else runs[run_count - 1].end = items[i + 1].offset;
        items[i].run = run_count - 1;
    }
    double pen = 0.0;
    double tab = memchr(text + base, '\t', (size_t)(length - base)) != NULL ? tab_width(app, size) : 0.0;
    int previous_run = -1;
    double baseline = y + baseline_offset(app, size);
    /* Each run takes the italic, weight and shift of its span; the node's own apply to the rest. */
    int base_italic = app->text_italic, base_weight = app->text_font_weight;
    int open_span = -1, open_face = 0, open_size64 = 0;
    double open_left = 0.0, open_text_left = 0.0, open_baseline = baseline;
    uint32_t open_color = color;
    for (int v = first; v < last; v++) {
        int r = items[visual[v]].run;
        if (r == previous_run) continue;
        previous_run = r;
        TextRun *run = &runs[r];
        int previous_span = open_span;
        if (run->span != open_span) {
            if (open_span >= 0) {
                const KuiTextSpan *closing = &app->text_spans[open_span];
                double inset = closing->end <= end ? span_inset(closing) : 0.0;
                double margin_right = closing->end <= end ? closing->margin_right : 0.0;
                span_box(app, open_span, x + open_left, x + pen + inset, x + open_text_left, x + pen,
                         open_face, open_size64, open_baseline, open_color);
                pen += inset + margin_right;
            }
            /* A cut between spans falls after the closing inset and before the opening one. */
            if (cuts != NULL) cuts->pen[run->start] = pen;
            if (run->span >= 0) {
                const KuiTextSpan *opening = &app->text_spans[run->span];
                /* A margin sets the box apart from the text before it, so the box starts after it. */
                if (opening->start >= start) pen += opening->margin_left;
                open_left = pen;
                if (opening->start >= start) pen += span_inset(opening);
                open_text_left = pen;
                open_face = run->face;
                open_size64 = run->size64;
                open_baseline = baseline - opening->shift;
                open_color = opening->color != 0 ? opening->color : color;
            }
            open_span = run->span;
        }
        int run_italic = base_italic, run_weight = base_weight;
        double run_shift = 0.0;
        uint32_t run_color = color;
        if (run->span >= 0) {
            const KuiTextSpan *shaped = &app->text_spans[run->span];
            if (shaped->flags & KUI_SPAN_ITALIC) run_italic = 1;
            if (shaped->weight > 0) run_weight = shaped->weight;
            if (shaped->color != 0) run_color = shaped->color;
            run_shift = shaped->shift;
        }
        app->text_italic = run_italic;
        app->text_font_weight = run_weight;
        set_size64(app, run->size64);
        double run_baseline = baseline - run_shift;
        hb_buffer_t *buffer = hb_buffer_create();
        hb_buffer_add_utf8(buffer, normalized, length - base, (unsigned int)(run->start - base), run->end - run->start);
        bool rtl = (run->level & 1) != 0;
        hb_buffer_set_direction(buffer, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
        hb_buffer_set_script(buffer, run->script);
        hb_buffer_guess_segment_properties(buffer);
        hb_feature_t features[KUI_FEATURES + 3];
        unsigned count_features = shape_features(app, features);
        hb_shape((hb_font_t *)app->hb_fonts[run->face], buffer, features, count_features);
        unsigned int glyph_count;
        hb_glyph_info_t *info = hb_buffer_get_glyph_infos(buffer, &glyph_count);
        hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(buffer, NULL);
        if (!hb_buffer_allocation_successful(buffer)) { hb_buffer_destroy(buffer); cuts = NULL; continue; }
        for (unsigned g = 0; base > 0 && g < glyph_count; g++) info[g].cluster += (uint32_t)base;
        /* HarfBuzz's FT backend returns fixed bitmap metrics at the selected strike.
         * Use CSS pixels for advances and offsets, as for the bitmap bearings below. */
        FT_Face run_face = app->faces[run->face];
        if (!FT_IS_SCALABLE(run_face) && run_face->size && run_face->size->metrics.y_ppem) {
            double ratio = run->size64 / (64.0 * run_face->size->metrics.y_ppem);
            for (unsigned g = 0; g < glyph_count; g++) {
                pos[g].x_advance = (hb_position_t)lround(pos[g].x_advance * ratio);
                pos[g].x_offset = (hb_position_t)lround(pos[g].x_offset * ratio);
                pos[g].y_offset = (hb_position_t)lround(pos[g].y_offset * ratio);
            }
        }
        apply_platform_advances(app, run->face, run->size64, info, pos, (int)glyph_count);
        int cluster_end = run->end;
        for (unsigned int i = 0; i < glyph_count;) {
            unsigned int next = i + 1;
            while (next < glyph_count && info[next].cluster == info[i].cluster) next++;
            int cluster_start = (int)info[i].cluster;
            if (!rtl) cluster_end = next < glyph_count ? (int)info[next].cluster : run->end;
            double left = pen;
            if (cuts != NULL) {
                bool safe = true;
                for (unsigned int g = i; g < next; g++)
                    if (hb_glyph_info_get_glyph_flags(&info[g]) & HB_GLYPH_FLAG_UNSAFE_TO_BREAK) safe = false;
                if (i > 0 || run->span == previous_span) cuts->pen[cluster_start] = pen;
                cuts->cut[cluster_start] = safe;
            }
            /* In a PDF the body of a letter stands for its text, and its marks do not. */
            unsigned int widest = i;
            for (unsigned int g = i + 1; app->pdf != NULL && g < next; g++)
                if (pos[g].x_advance > pos[widest].x_advance) widest = g;
            for (unsigned int g = i; g < next; g++) {
                double glyph_x = x + pen;
                if (app->text_sink != NULL)
                    sink_glyph(app, run->face, info[g].codepoint, run->size64,
                               pen + (double)pos[g].x_offset / 64.0, -(double)pos[g].y_offset / 64.0);
                if (out != NULL && produced < capacity &&
                    (!app->text_cull || (glyph_x > app->text_window[0] && glyph_x < app->text_window[2]))) {
                    double density = face_density(app, app->faces[run->face]);
                    double px = (x + pen + (double)pos[g].x_offset / 64.0) * density;
                    double quarter = floor(px * 8.0 + 0.5);
                    double anchor = floor(quarter / 8.0);
                    int phase = (int)(quarter - anchor * 8.0);
                    double py = (run_baseline - (double)pos[g].y_offset / 64.0) * density;
                    /* Skia snaps horizontal text's baseline to the nearest
                     * device pixel; only x keeps subpixel phases. */
                    double anchor_y = floor(py + 0.5);
                    KuiGlyph *glyph = glyph_get(app, run->size64, run->face, info[g].codepoint, 0, phase, run_color);
                    if (glyph != NULL && glyph->width > 0 && glyph->height > 0) {
                        KuiQuad *quad = &out[produced++];
                        memset(quad, 0, sizeof(*quad));
                        /* `anchor` is in device pixels (it was multiplied by the density the
                         * face rasterises at), while the bitmap's bearings are in its own strike
                         * pixels. A fixed-strike face (colour emoji) rasterises at a strike other
                         * than the requested size, so the anchor and the bearing take different
                         * scales; dividing the sum broke a 17 px emoji at a 20 px strike. */
                        double anchor_scale = density > 0.0 ? density : 1.0;
                        quad->x = (float)(anchor / anchor_scale + glyph->bearing_x / glyph->raster_scale);
                        quad->y = (float)(anchor_y / anchor_scale - glyph->bearing_y / glyph->raster_scale);
                        quad->w = (float)(glyph->width / glyph->raster_scale);
                        quad->h = (float)(glyph->height / glyph->raster_scale);
                        quad->u0 = glyph->u0; quad->v0 = glyph->v0;
                        quad->u1 = glyph->u1; quad->v1 = glyph->v1;
                        if (glyph->colored) {
                            /* A colour glyph keeps its own pixels; the quad only carries alpha. */
                            quad->color[0] = quad->color[1] = quad->color[2] = 1.0f;
                            quad->color[3] = (float)((run_color & 0xFF) / 255.0);
                            quad->points[2] = 1.0f;
                        } else {
                            for (int c = 0; c < 4; c++) quad->color[c] = color_component(run_color, 24 - c * 8);
                        }
                        if (app->pdf != NULL)
                            kui_pdf_glyph(app, quad, run->face, info[g].codepoint, run->size64,
                                          x + pen + (double)pos[g].x_offset / 64.0,
                                          run_baseline - (double)pos[g].y_offset / 64.0,
                                          text + cluster_start, g == widest ? cluster_end - cluster_start : 0);
                        if (app->text_vertical) {
                            /* Use the shaped run's advances down the column. Full-width
                             * CJK stays upright. Latin runs turn clockwise. */
                            const char *at = text + cluster_start;
                            uint32_t cp = next_codepoint(&at);
                            double center = x + line_height(app, size) * 0.5;
                            if (fallback_index_for(cp) == 4 || kui_emoji_codepoint(cp)) {
                                hb_position_t ox, oy;
                                hb_font_get_glyph_v_origin(app->hb_fonts[run->face], info[g].codepoint, &ox, &oy);
                                quad->x += (float)(center - x - pen - ox / 64.0);
                                quad->y += (float)(y + pen + oy / 64.0 - run_baseline);
                            } else {
                                quad->xform[1] = 1;
                                quad->xform[2] = -1;
                                quad->xform2[0] = (float)(center + y + line_height(app, size) * 0.5);
                                quad->xform2[1] = (float)(y - x);
                            }
                        }
                        quad->kind = 6;
                    }
                }
                pen += tab > 0.0 && text[info[g].cluster] == '\t' ? tab - fmod(pen, tab) :
                       fabs((double)pos[g].x_advance / 64.0);
            }
            if (app->text_sink != NULL) app->text_sink->out->letters++;
            pen += app->text_letter_spacing;
            if (cluster_start < length && normalized[cluster_start - base] == ' ')
                pen += app->text_word_spacing;
            if (geometry != NULL) {
                KuiScratchMark cell_mark = kui_scratch_mark(app);
                int few_boundaries[32];
                hb_position_t few_carets[32];
                int *boundaries = few_boundaries;
                hb_position_t *carets = few_carets;
                size_t bytes = (size_t)(cluster_end - cluster_start) + 2;
                if (bytes > 32) {
                    boundaries = kui_scratch(app, bytes * sizeof(*boundaries));
                    carets = kui_scratch(app, bytes * sizeof(*carets));
                    if (boundaries == NULL || carets == NULL) { kui_scratch_release(app, cell_mark); break; }
                }
                int cells = 1;
                boundaries[0] = cluster_start;
                for (int b = cluster_start + 1; b < cluster_end; b++)
                    if (graphemes[b - 1 - base] == GRAPHEMEBREAK_BREAK) boundaries[cells++] = b;
                boundaries[cells] = cluster_end;
                unsigned int caret_count = (unsigned int)(cells - 1);
                unsigned int available = 0;
                if (cells > 1 && next == i + 1)
                    available = hb_ot_layout_get_ligature_carets((hb_font_t *)app->hb_fonts[run->face],
                        rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR, info[i].codepoint, 0, &caret_count, carets);
                bool font_carets = available == (unsigned int)(cells - 1) && caret_count == available;
                for (unsigned int c = 0; font_carets && c < caret_count; c++)
                    if (carets[c] <= 0 || carets[c] / 64.0 >= pen - left ||
                        (c > 0 && carets[c] <= carets[c - 1])) font_carets = false;
                for (int c = 0; c < cells && geometry->count < (int)room; c++) {
                    int logical = rtl ? cells - c - 1 : c;
                    double x0 = c == 0 ? left : font_carets ? left + carets[c - 1] / 64.0 : left + (pen - left) * c / cells;
                    double x1 = c + 1 == cells ? pen : font_carets ? left + carets[c] / 64.0 : left + (pen - left) * (c + 1) / cells;
                    geometry->clusters[geometry->count++] = (TextCluster){boundaries[logical], boundaries[logical + 1], x0, x1, rtl};
                }
                kui_scratch_release(app, cell_mark);
            }
            if (rtl) cluster_end = cluster_start;
            i = next;
        }
        hb_buffer_destroy(buffer);
    }
    if (open_span >= 0) {
        const KuiTextSpan *closing = &app->text_spans[open_span];
        double inset = closing->end <= end ? span_inset(closing) : 0.0;
        double margin_right = closing->end <= end ? closing->margin_right : 0.0;
        span_box(app, open_span, x + open_left, x + pen + inset, x + open_text_left, x + pen,
                 open_face, open_size64, open_baseline, open_color);
        pen += inset + margin_right;
    }
    app->text_italic = base_italic;
    app->text_font_weight = base_weight;
    if (geometry != NULL) geometry->width = pen;
    if (width != NULL) *width = pen;
    if (cuts != NULL) {
        for (int i = 1; i < count; i++) if (items[i].joined) cuts->cut[items[i].offset] = false;
        cuts->pen[length] = pen;
        cuts->cut[length] = true;
        cuts->scripted[length] = scripted;
        cuts->exact = app->text_span_count == 0 && app->text_letter_spacing == 0.0 && app->text_word_spacing == 0.0;
        cuts->valid = !bidi && tab == 0.0;
    }
done:
    kui_scratch_release(app, mark);
    return produced;
}

static int shape_line(KuiAppRec *app, const char *text, int start, int end, double size,
                      double x, double y, uint32_t color, KuiQuad *out, int capacity,
                      TextGeometry *geometry) {
    return shape_text(app, text, start, end, size, x, y, color, out, capacity, geometry, NULL, NULL);
}

/* The background and border quads of the span boxes shape_line recorded for a line. Each box
 * gets the same 1px fringe as a node's fill and ring; the caller applies the node's opacity. */
static int span_quads(const KuiAppRec *app, KuiQuad *out, int capacity) {
    int produced = 0;
    for (int b = 0; b < app->text_span_box_count; b++) {
        const KuiTextSpanBox *box = &app->text_span_boxes[b];
        const KuiTextSpan *s = &app->text_spans[box->span];
        double width = box->x1 - box->x0, height = box->bottom - box->top;
        if (width <= 0.0 || height <= 0.0) continue;
        float radius = (float)fmin(fmax(s->radius, 0.0), fmin(width, height) * 0.5);
        if ((s->background & 0xFFu) != 0 && produced < capacity) {
            KuiQuad *quad = &out[produced++];
            memset(quad, 0, sizeof(*quad));
            quad->x = (float)(box->x0 - 1.0);
            quad->y = (float)(box->top - 1.0);
            quad->w = (float)(width + 2.0);
            quad->h = (float)(height + 2.0);
            quad->points[4] = 1.0f;
            quad->points[5] = 1.0f;
            for (int c = 0; c < 4; c++) {
                quad->color[c] = color_component(s->background, 24 - c * 8);
                quad->color2[c] = quad->color[c];
                quad->radii[c] = radius;
            }
            quad->kind = 0;
        }
        if (s->border > 0.0 && (s->border_color & 0xFFu) != 0 && produced < capacity) {
            KuiQuad *quad = &out[produced++];
            memset(quad, 0, sizeof(*quad));
            quad->x = (float)(box->x0 - 1.0);
            quad->y = (float)(box->top - 1.0);
            quad->w = (float)(width + 2.0);
            quad->h = (float)(height + 2.0);
            quad->points[4] = 1.0f;
            quad->points[5] = 1.0f;
            for (int c = 0; c < 4; c++) {
                quad->color[c] = color_component(s->border_color, 24 - c * 8);
                quad->radii[c] = radius;
                quad->border[c] = (float)s->border;
            }
            quad->kind = 4;
        }
        if (box->underline && box->text_x1 > box->text_x0 && produced < capacity) {
            rule_quad(&out[produced++], box->text_x0, box->text_x1, box->under_top, box->under_bottom, box->color);
        }
        if (box->strike && box->text_x1 > box->text_x0 && produced < capacity) {
            rule_quad(&out[produced++], box->text_x0, box->text_x1, box->strike_top, box->strike_bottom, box->color);
        }
    }
    return produced;
}

/* One line of a text node: its span boxes first, then its glyphs, so no box covers a glyph. */
static int emit_line(KuiAppRec *app, const char *text, int start, int end, double size, double x,
                     double y, uint32_t color, KuiQuad *out, int capacity) {
    /* Each span's box paints up to four quads: fill, border, underline and strikethrough. */
    int reserve = app->text_span_count * 4;
    if (reserve > capacity) reserve = 0;
    int glyphs = shape_line(app, text, start, end, size, x, y, color, out + reserve,
                            capacity - reserve, NULL);
    if (app->text_span_count == 0) return glyphs;
    int boxes = span_quads(app, out, reserve);
    if (boxes != reserve && glyphs > 0)
        memmove(out + boxes, out + reserve, (size_t)glyphs * sizeof(KuiQuad));
    return boxes + glyphs;
}

static double measure_cuts(KuiAppRec *app, const char *text, int length, double size, TextCuts *cuts) {
    if (cuts != NULL) cuts->valid = false;
    if (length <= 0) return 0.0;
    KuiScratchMark mark = kui_scratch_mark(app);
    char *buffer = kui_scratch(app, (size_t)length + 1);
    if (buffer == NULL) return 0.0;
    memcpy(buffer, text, (size_t)length);
    buffer[length] = '\0';
    double width;
    shape_text(app, buffer, 0, length, size, 0, 0, 0, NULL, 0, NULL, cuts, &width);
    kui_scratch_release(app, mark);
    return width;
}

static double measure_range(KuiAppRec *app, const char *text, int length, double size) {
    return measure_cuts(app, text, length, size, NULL);
}

#define KUI_ELLIPSIS_UTF8 "\xE2\x80\xA6"

/* Width of text[from, to), with the bound spans moved to that range's origin. `cuts`, if any, takes
 * offsets from `from`. */
static double measure_span(KuiAppRec *app, const char *text, int from, int to, double size, TextCuts *cuts) {
    if (app->text_span_count == 0) return measure_cuts(app, text + from, to - from, size, cuts);
    KuiTextSpan moved[KUI_TEXT_SPAN_CAP];
    for (int i = 0; i < app->text_span_count; i++) {
        moved[i] = app->text_spans[i];
        moved[i].start -= from;
        moved[i].end -= from;
    }
    const KuiTextSpan *saved = app->text_spans;
    app->text_spans = moved;
    double width = measure_cuts(app, text + from, to - from, size, cuts);
    app->text_spans = saved;
    return width;
}

static int compare_int_asc(const void *left, const void *right) {
    int a = *(const int *)left;
    int b = *(const int *)right;
    return (a > b) - (a < b);
}

/* The ellipsis is no part of the text, so no span of it applies. */
static double measure_ellipsis(KuiAppRec *app, double size) {
    int spans = app->text_span_count;
    app->text_span_count = 0;
    double width = measure_range(app, KUI_ELLIPSIS_UTF8, 3, size);
    app->text_span_count = spans;
    return width;
}

/* Largest cluster-ending prefix whose shaped advance plus one ellipsis fits
 * max_width. Cluster boundaries come from the same HarfBuzz runs that paint
 * the line, so truncation never splits a shaping cluster. Returns -1 when the
 * full text already fits; returns 0 when only the ellipsis fits. */
/* Where the last line that a limit allows is cut, so that an ellipsis fits behind it. */
static int shortened_end(KuiAppRec *app, const char *text, int start, int end, double size, double max_width, double *width) {
    double room = max_width - measure_ellipsis(app, size);
    for (;; end--) {
        while (end > start && ((unsigned char)text[end] & 0xC0) == 0x80) end--;
        while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\n')) end--;
        KuiScratchMark mark = kui_scratch_mark(app);
        TextGeometry geometry;
        shape_line(app, text, start, end, size, 0, 0, 0, NULL, 0, &geometry);
        kui_scratch_release(app, mark);
        *width = end > start ? geometry.width : 0.0;
        if (*width <= room || end <= start) return end;
    }
}

static int ellipsis_prefix(KuiAppRec *app, const char *text, int end, double size,
                           double max_width, double *prefix_width) {
    if (end <= 0 || max_width <= 0.0) return -1;
    /* Text far past the edge cannot change where the cut falls, so a long line is read only that far. */
    for (int near = 1024; near < end; near *= 2) {
        int whole = near;
        while (whole > 0 && ((unsigned char)text[whole] & 0xC0) == 0x80) whole--;
        if (measure_range(app, text, whole, size) > max_width + size * 4.0) {
            end = whole;
            break;
        }
    }
    KuiScratchMark mark = kui_scratch_mark(app);
    int best = -1;
    TextGeometry geometry;
    shape_line(app, text, 0, end, size, 0, 0, 0, NULL, 0, &geometry);
    if (geometry.count <= 0 || geometry.width <= max_width) goto done;
    double ellipsis = measure_ellipsis(app, size);
    int *cuts = kui_scratch(app, (size_t)geometry.count * sizeof(*cuts));
    if (cuts == NULL) goto done;
    int cut_count = 0;
    for (int i = 0; i < geometry.count; i++) {
        int cut = geometry.clusters[i].end;
        if (cut > 0 && cut <= end) cuts[cut_count++] = cut;
    }
    if (cut_count == 0) goto done;
    qsort(cuts, (size_t)cut_count, sizeof(cuts[0]), compare_int_asc);
    int unique = 1;
    for (int i = 1; i < cut_count; i++)
        if (cuts[i] != cuts[unique - 1]) cuts[unique++] = cuts[i];
    cut_count = unique;
    double best_width = 0.0;
    int lo = 0;
    int hi = cut_count - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        int cut = cuts[mid];
        double width = measure_range(app, text, cut, size);
        if (width + ellipsis <= max_width) {
            best = cut;
            best_width = width;
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    if (best < 0) {
        if (ellipsis > max_width) goto done;
        best = 0;
        best_width = 0.0;
    }
    *prefix_width = best_width;
done:
    kui_scratch_release(app, mark);
    return best;
}

static double geometry_caret(const TextGeometry *geometry, int index) {
    for (int i = 0; i < geometry->count; i++) {
        const TextCluster *cluster = &geometry->clusters[i];
        if (index >= cluster->start && index < cluster->end)
            return cluster->rtl ? cluster->right : cluster->left;
    }
    for (int i = 0; i < geometry->count; i++) {
        const TextCluster *cluster = &geometry->clusters[i];
        if (index == cluster->end) return cluster->rtl ? cluster->left : cluster->right;
    }
    return 0.0;
}

static int geometry_index(const TextGeometry *geometry, double x) {
    double distance = HUGE_VAL;
    int index = 0;
    for (int i = 0; i < geometry->count; i++) {
        const TextCluster *cluster = &geometry->clusters[i];
        double leading = cluster->rtl ? cluster->right : cluster->left;
        double trailing = cluster->rtl ? cluster->left : cluster->right;
        if (fabs(x - leading) < distance) { distance = fabs(x - leading); index = cluster->start; }
        if (fabs(x - trailing) < distance) { distance = fabs(x - trailing); index = cluster->end; }
    }
    return index;
}

static int next_utf8_offset(const char *text, int offset, int length) {
    if (offset >= length) {
        return length;
    }
    const char *cursor = text + offset;
    next_codepoint(&cursor);
    int next = (int)(cursor - text);
    return next > offset ? next : offset + 1;
}

static bool collapses_whitespace(int mode) {
    return mode == KUI_WHITE_SPACE_NORMAL || mode == KUI_WHITE_SPACE_NOWRAP || mode == KUI_WHITE_SPACE_PRE_LINE;
}

/* Writes the text as CSS collapses it, never longer than the source, and the source offset of each byte.
 * A mode that keeps white space draws the source itself. */
static int normalize_whitespace(const char *source, int mode, char *text, int *map) {
    int at = 0, out = 0, pending = -1;
    while (source[at]) {
        int start = at;
        const char *cursor = source + at;
        uint32_t cp = next_codepoint(&cursor);
        at = (int)(cursor - source);
        bool newline = cp == '\r' || cp == '\n' || cp == '\f';
        if (cp == '\r' && source[at] == '\n') at++;
        if (newline && mode == KUI_WHITE_SPACE_PRE_LINE) {
            pending = -1;
            if (map != NULL) map[out] = start;
            text[out++] = '\n';
            continue;
        }
        if (cp == ' ' || cp == '\t' || newline) {
            if (pending < 0) pending = start;
            continue;
        }
        if (pending >= 0 && out > 0 && text[out - 1] != '\n') {
            if (map != NULL) map[out] = pending;
            text[out++] = ' ';
        }
        pending = -1;
        int bytes = at - start;
        for (int i = 0; i < bytes; i++) {
            if (map != NULL) map[out] = start + i;
            text[out++] = source[start + i];
        }
    }
    text[out] = '\0';
    if (map != NULL) map[out] = at;
    return out;
}

static int trim_line_end(const char *text, int start, int end) {
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t')) end--;
    return end;
}


/* Unicode 17 UAX #14 post-process for the line-break opportunities produced by
 * libunibreak. The library leaves a handful of CJ, quotation and East Asian
 * punctuation cases unresolved; these rules are checked against the official
 * LineBreakTest in engine/tests/test_uax14_conformance.c. */
static bool lb_cj(uint32_t c) {
    return c == 0x3041 || c == 0x3043 || c == 0x3045 || c == 0x3047 || c == 0x3049 ||
           c == 0x3063 || c == 0x3083 || c == 0x3085 || c == 0x3087 || c == 0x308E ||
           (c >= 0x3095 && c <= 0x3096) || c == 0x30A1 || c == 0x30A3 || c == 0x30A5 ||
           c == 0x30A7 || c == 0x30A9 || c == 0x30C3 || c == 0x30E3 || c == 0x30E5 ||
           c == 0x30E7 || c == 0x30EE || (c >= 0x30F5 && c <= 0x30F6) || c == 0x30FC ||
           (c >= 0x31F0 && c <= 0x31FF) || (c >= 0xFF67 && c <= 0xFF6F) || c == 0xFF70 ||
           c == 0x1B132 || (c >= 0x1B150 && c <= 0x1B152) || c == 0x1B155 ||
           (c >= 0x1B164 && c <= 0x1B167);
}
static bool lb_cm(uint32_t c) {
    return (c >= 0x300 && c <= 0x36F) || (c >= 0x1AB0 && c <= 0x1AFF) ||
           (c >= 0x1DC0 && c <= 0x1DFF) || (c >= 0x20D0 && c <= 0x20FF) ||
           (c >= 0xFE20 && c <= 0xFE2F);
}
static bool lb_ea(uint32_t c) {
    return (c >= 0x2E80 && c <= 0x303E) || (c >= 0x3040 && c <= 0x33FF) ||
           (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7A3) ||
           (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF00 && c <= 0xFFEF) ||
           (c >= 0x20000 && c <= 0x3FFFD);
}
static bool lb_al(uint32_t c) {
    return (c >= 0x41 && c <= 0x5A) || (c >= 0x61 && c <= 0x7A) ||
           (c >= 0xC0 && c <= 0x24F);
}
static uint32_t lb_base_before(const uint32_t *cps, int i) {
    while (i >= 0 && lb_cm(cps[i])) i--;
    return i >= 0 ? cps[i] : 0;
}

void kui_text_line_breaks(const char *text, int length, char *breaks) {
    if (text == NULL || breaks == NULL || length <= 0) return;
    set_linebreaks_utf8((const utf8_t *)text, (size_t)length, "en", breaks);
    uint32_t few_cps[256];
    int few_ends[256];
    void *many = length > 256 ? malloc((size_t)length * (sizeof(uint32_t) + sizeof(int))) : NULL;
    if (length > 256 && many == NULL) return;
    uint32_t *cps = many != NULL ? many : few_cps;
    int *ends = many != NULL ? (int *)(cps + length) : few_ends;
    int count = 0;
    const char *cursor = text;
    while ((int)(cursor - text) < length && count < length) {
        uint32_t cp = next_codepoint(&cursor);
        if (cp == 0 && cursor == text + count) cursor++;
        cps[count] = cp;
        ends[count] = (int)(cursor - text);
        count++;
    }
    for (int i = 0; i + 1 < count; i++) {
        bool allow = breaks[ends[i] - 1] != LINEBREAK_NOBREAK;
        uint32_t prev = cps[i], next = cps[i + 1];
        if (lb_cj(next)) {
            uint32_t pv = lb_base_before(cps, i);
            bool suppress = true;
            if (!lb_cm(prev) && (pv == 0x0B || pv == 0x0C || pv == 0x0D || pv == 0x0A ||
                                 pv == 0x85 || pv == 0x2028 || pv == 0x2029 ||
                                 pv == 0xFFFC || pv == 0x200B)) suppress = false;
            else if (prev == 0x20) {
                int j = i - 1;
                while (j >= 0 && (cps[j] == 0x20 || lb_cm(cps[j]))) j--;
                if (j >= 0) {
                    uint32_t q = cps[j];
                    suppress = (q == 0x7D || q == 0x29 || q == 0x5D || q == 0x232A ||
                                q == 0x3009 || q == 0x300B || q == 0x300D || q == 0x300F);
                } else suppress = false;
            }
            if (suppress) allow = false;
        }
        if (lb_cj(lb_base_before(cps, i)) &&
            (next == 0xFE6A || next == 0x0025 || next == 0xFF05)) allow = true;
        if (lb_cm(prev) && lb_base_before(cps, i) == 0xFFFC && lb_cj(next)) allow = true;
        if (i == 0 && cps[0] == 0x201D) allow = false;
        if (next == 0x201C && lb_ea(prev) && prev != 0x20 &&
            !(i + 2 < count && lb_ea(cps[i + 2]))) allow = false;
        if (prev == 0x20 && i > 0 && (cps[i - 1] == 0x201C || cps[i - 1] == 0x201D) &&
            lb_al(next)) allow = true;
        if (prev == 0x201D) {
            bool pe = i > 0 && lb_ea(cps[i - 1]);
            if (!pe || !lb_ea(next)) allow = false;
        }
        if (next == 0x2018) {
            bool pe = lb_ea(prev);
            bool ne = i + 2 < count && lb_ea(cps[i + 2]);
            if (!pe || !ne) allow = false;
        }
        if (prev == 0x20 && next == 0x2013) allow = true;
        breaks[ends[i] - 1] = allow ? LINEBREAK_ALLOWBREAK : LINEBREAK_NOBREAK;
    }
    free(many);
}

static uint32_t codepoint_before(const char *text, int offset) {
    int start = offset - 1;
    while (start > 0 && ((unsigned char)text[start] & 0xC0) == 0x80) start--;
    const char *cursor = text + start;
    return next_codepoint(&cursor);
}

static bool is_cjk_codepoint(uint32_t codepoint) {
    return (codepoint >= 0x2E80 && codepoint <= 0x9FFF) ||
           (codepoint >= 0xAC00 && codepoint <= 0xD7AF) ||
           (codepoint >= 0xF900 && codepoint <= 0xFAFF) ||
           (codepoint >= 0x3040 && codepoint <= 0x30FF);
}

/* The first normalized offset whose source offset is at or past the given source offset. Text drawn as
 * it was given has no map. */
static int normalized_offset(const int *source, int length, int offset) {
    if (source == NULL) return offset < 0 ? 0 : offset < length ? offset : length;
    int low = 0, high = length;
    while (low < high) {
        int middle = (low + high) / 2;
        if (source[middle] < offset) low = middle + 1;
        else high = middle;
    }
    return low;
}

/* A node's spans in the normalized text, with their colors mapped through the theme. */
static int map_node_spans(const KuiAppRec *app, const KuiNodeRec *node, const int *source, int length,
                          KuiTextSpan *out) {
    int count = 0;
    if (node->secure) return 0;
    for (int i = 0; i < node->span_count && i < KUI_TEXT_SPAN_CAP; i++) {
        const KuiTextSpan *span = &app->text_span_arena[node->span_first + i];
        int from = normalized_offset(source, length, span->start);
        int to = normalized_offset(source, length, span->end);
        if (to <= from) continue;
        out[count] = *span;
        out[count].start = from;
        out[count].end = to;
        /* A span without a family draws from the node's family, so its italic face is the node's. */
        if (span->family < 0) out[count].family = node->style.font_family;
        out[count].color = kui_theme_color(span->color);
        /* The pointer takes a span's hover color, and a press its active color, which wins over hover. */
        if (node->span_first + i + 1 == app->hover_text_span && span->hover_color != 0)
            out[count].color = kui_theme_color(span->hover_color);
        if (node->span_first + i + 1 == app->press_text_span && span->active_color != 0)
            out[count].color = kui_theme_color(span->active_color);
        out[count].background = kui_theme_color(span->background);
        out[count].border_color = kui_theme_color(span->border_color);
        count++;
    }
    return count;
}

/* Floats beside a text node shorten its lines. A line at [top, top + line height) gives up the
 * width of each float whose band reaches it. A float that leaves no room for text is ignored, so
 * a line never collapses to nothing. */
static void line_wrap(const KuiWrap *wrap, double max_width, double top, double *left, double *right) {
    *left = 0.0;
    *right = 0.0;
    if (wrap == NULL || max_width <= 0.0) return;
    if (wrap->left > 0.0f && top < (double)wrap->left_bottom) *left = (double)wrap->left;
    if (wrap->right > 0.0f && top < (double)wrap->right_bottom) *right = (double)wrap->right;
    if (max_width - *left - *right <= 0.0) {
        *left = 0.0;
        *right = 0.0;
    }
}

bool kui_text_shape_each_line = false;

/* A paragraph shaped once, for the widths of the lines it is broken into. */
typedef struct {
    int from, to;
    TextCuts cuts;
} ParagraphShape;

/* Shapes text[start, limit) unless the shape at hand can be cut at `start`. */
static void paragraph_line(KuiAppRec *app, ParagraphShape *shape, const char *text, int start, int limit, double size) {
    if (shape->from >= 0 && shape->to == limit) {
        const TextCuts *cuts = &shape->cuts;
        int at = start - shape->from;
        if (!cuts->valid) return;
        /* Punctuation at the start of a line takes its script from the line, not from the text before. */
        int after = next_utf8_offset(text, start, limit) - shape->from;
        if (cuts->cut[at] && (cuts->one_script || cuts->scripted[after] > cuts->scripted[at])) return;
    }
    shape->from = start;
    shape->to = limit;
    measure_span(app, text, start, limit, size, &shape->cuts);
}

/* Whether text[start, end) is so far from `limit` pixels that joining or kerning at its ends cannot change
 * the answer: 1 when it is wider, -1 when it fits, 0 when only its own shape can tell. */
static int plainly_fits(const ParagraphShape *shape, int start, int end, double size, double limit) {
    if (shape->from < 0 || !shape->cuts.valid || !shape->cuts.exact || kui_text_shape_each_line || end <= start) return 0;
    double width = shape->cuts.pen[end - shape->from] - shape->cuts.pen[start - shape->from];
    double doubt = 2.0 * size;
    return width > limit + doubt ? 1 : width < limit - doubt ? -1 : 0;
}

/* Width of text[start, end), from the paragraph's shape where it holds and from a shape of its own
 * where it does not. `exact` asks for the bits that shaping the line by itself gives. */
static double line_width(KuiAppRec *app, const ParagraphShape *shape, const char *text, int start, int end,
                         double size, bool exact) {
    const TextCuts *cuts = &shape->cuts;
    if (end <= start) return 0.0;
    if (shape->from >= 0 && end <= shape->to && cuts->valid && (cuts->exact || !exact) && !kui_text_shape_each_line) {
        int from = start - shape->from, to = end - shape->from;
        bool scripted = cuts->scripted[to] > cuts->scripted[from] || cuts->scripted[shape->to - shape->from] == 0;
        if (cuts->cut[to] && scripted) return cuts->pen[to] - cuts->pen[from];
    }
    return measure_span(app, text, start, end, size, NULL);
}

/* Lines as byte ranges with their widths. */
typedef struct {
    int *starts, *ends;
    double *widths;
    int count;
} TextLines;

/* Every line takes a byte or follows a separator, so a text has at most one line more than bytes. */
static bool lines_reserve(KuiAppRec *app, TextLines *lines, int length) {
    size_t most = (size_t)length + 1;
    lines->count = 0;
    lines->widths = kui_scratch(app, most * sizeof(*lines->widths));
    lines->starts = kui_scratch(app, most * sizeof(*lines->starts));
    lines->ends = kui_scratch(app, most * sizeof(*lines->ends));
    return lines->widths != NULL && lines->starts != NULL && lines->ends != NULL;
}

/* The lines of the paragraphs of long texts, by content and style, so an edit lays out the paragraph it
 * touches and finds the others. */
struct KuiParagraph {
    KuiParagraph *next;
    uint64_t hash, check;
    unsigned long long frame;
    int length, count;
    double widths[]; /* then the starts and the ends */
};

/* Past this, only what the last frames used stays. */
#define KUI_PARAGRAPH_BYTES ((size_t)4 * 1024 * 1024)

/* What besides its characters decides how a paragraph breaks. */
typedef struct {
    double max_width, letter_spacing, word_spacing, density, indent, size;
    int mode, weight, face, italic, features, overflow_wrap, word_break;
} ParagraphStyle;

static size_t paragraph_bytes(int count) {
    return sizeof(KuiParagraph) + (size_t)count * (sizeof(double) + 2 * sizeof(int));
}

/* Drops the paragraphs no text used in the last `frames` frames; -1 drops them all. */
static void paragraphs_drop(KuiAppRec *app, int frames) {
    for (int b = 0; b < app->paragraph_buckets; b++) {
        KuiParagraph **link = &app->paragraphs[b];
        while (*link != NULL) {
            KuiParagraph *entry = *link;
            if (frames >= 0 && app->frame - entry->frame <= (unsigned long long)frames) {
                link = &entry->next;
                continue;
            }
            *link = entry->next;
            app->paragraph_bytes -= paragraph_bytes(entry->count);
            app->paragraph_count--;
            free(entry);
        }
    }
    if (frames >= 0) return;
    free(app->paragraphs);
    app->paragraphs = NULL;
    app->paragraph_buckets = 0;
}

static KuiParagraph *paragraph_find(KuiAppRec *app, uint64_t hash, uint64_t check, int length) {
    if (app->paragraph_buckets == 0) return NULL;
    KuiParagraph *entry = app->paragraphs[hash & (uint64_t)(app->paragraph_buckets - 1)];
    while (entry != NULL && (entry->hash != hash || entry->check != check || entry->length != length))
        entry = entry->next;
    if (entry != NULL) entry->frame = app->frame;
    return entry;
}

/* Keeps the lines from `first` on as the lines of the paragraph that starts at `from`. */
static void paragraph_store(KuiAppRec *app, uint64_t hash, uint64_t check, int from, int length,
                            const TextLines *lines, int first) {
    if (app->paragraph_bytes > KUI_PARAGRAPH_BYTES && app->paragraph_swept != app->frame) {
        app->paragraph_swept = app->frame;
        paragraphs_drop(app, 1);
    }
    if (app->paragraph_count >= app->paragraph_buckets) {
        paragraphs_drop(app, KUI_TEXT_EMIT_FRAMES);
        if (app->paragraph_count * 2 >= app->paragraph_buckets) {
            int buckets = app->paragraph_buckets > 0 ? app->paragraph_buckets * 2 : 64;
            KuiParagraph **table = calloc((size_t)buckets, sizeof(*table));
            if (table == NULL) return;
            for (int b = 0; b < app->paragraph_buckets; b++) {
                for (KuiParagraph *entry = app->paragraphs[b], *next; entry != NULL; entry = next) {
                    next = entry->next;
                    KuiParagraph **slot = &table[entry->hash & (uint64_t)(buckets - 1)];
                    entry->next = *slot;
                    *slot = entry;
                }
            }
            free(app->paragraphs);
            app->paragraphs = table;
            app->paragraph_buckets = buckets;
        }
    }
    int count = lines->count - first;
    KuiParagraph *entry = malloc(paragraph_bytes(count));
    if (entry == NULL) return;
    KuiParagraph **slot = &app->paragraphs[hash & (uint64_t)(app->paragraph_buckets - 1)];
    *entry = (KuiParagraph){.next = *slot, .hash = hash, .check = check, .frame = app->frame, .length = length, .count = count};
    int *starts = (int *)(entry->widths + count), *ends = starts + count;
    for (int i = 0; i < count; i++) {
        entry->widths[i] = lines->widths[first + i];
        starts[i] = lines->starts[first + i] - from;
        ends[i] = lines->ends[first + i] - from;
    }
    *slot = entry;
    app->paragraph_count++;
    app->paragraph_bytes += paragraph_bytes(count);
}

static void paragraph_hash(const ParagraphStyle *style, const char *text, int length, uint64_t *hash, uint64_t *check) {
    *hash = kui_hash_block(kui_hash_block(1469598103934665603ull, style, sizeof(*style)), text, (size_t)length);
    *check = kui_hash_block(kui_hash_block(0x9E3779B97F4A7C15ull, text, (size_t)length), style, sizeof(*style));
}

static ParagraphStyle paragraph_style(KuiAppRec *app, double size, double max_width, int mode) {
    ParagraphStyle style;
    memset(&style, 0, sizeof(style));
    style.max_width = max_width;
    style.letter_spacing = app->text_letter_spacing;
    style.word_spacing = app->text_word_spacing;
    style.density = layout_density(app);
    style.size = size;
    style.mode = mode;
    style.weight = font_weight(app);
    style.face = app->text_face;
    style.italic = app->text_italic;
    style.features = app->text_features;
    style.overflow_wrap = app->text_overflow_wrap;
    style.word_break = app->text_word_break;
    return style;
}

static void line_hash(const ParagraphStyle *style, const char *text, const char *breaks, int length,
                      uint64_t *hash, uint64_t *check) {
    paragraph_hash(style, text, length, hash, check);
    *hash = kui_hash_block(*hash, breaks, (size_t)length);
    *check = kui_hash_block(*check, breaks, (size_t)length);
}

/* Where to stop shaping a long paragraph for the line at `start`: the end of the part already shaped while
 * the line may well fit in it, or a new part, twice as long when the line has read past the last one. */
static int shape_part(const char *text, const ParagraphShape *shape, int start, int limit, int reached) {
    int at = shape->from >= 0 ? shape->to : 0;
    if (reached == 0 && (at == limit || at - start > KUI_WHOLE_PARAGRAPH / 2)) return at;
    at = reached == 0 ? start + 2 * KUI_WHOLE_PARAGRAPH : start + 2 * (reached - start) + KUI_WHOLE_PARAGRAPH;
    if (at >= limit) return limit;
    while (((unsigned char)text[at] & 0xC0) == 0x80) at--;
    return at;
}

/* Breaks the paragraph text[start, limit) and appends its lines. `breaks` holds the opportunities from
 * text[breaks_from] on. */
static void break_paragraph(KuiAppRec *app, const char *text, int start, int limit, const char *breaks,
                            int breaks_from, double size, double max_width, int mode, double line_h,
                            const KuiWrap *wrap, TextLines *lines) {
    bool preserve = mode == KUI_WHITE_SPACE_PRE || mode == KUI_WHITE_SPACE_PRE_WRAP ||
                    mode == KUI_WHITE_SPACE_BREAK_SPACES;
    bool hang = mode == KUI_WHITE_SPACE_PRE_WRAP;
    KuiScratchMark mark = kui_scratch_mark(app);
    /* A paragraph longer than this is shaped a part at a time, and each of its lines is kept: an edit then
     * breaks the lines around it and finds the others. */
    bool parts = limit - start > KUI_WHOLE_PARAGRAPH && app->text_span_count == 0 && max_width > 0.0;
    bool keep = parts && wrap == NULL && !kui_text_shape_each_line;
    ParagraphStyle style;
    int look = 0;
    if (keep) {
        /* A line is decided by the characters it could hold and the few after it. */
        style = paragraph_style(app, size, max_width, mode | 256);
        look = 128 + (int)fmin(4.0 * max_width / size, 4096.0);
    }
    int whole = start, first = lines->count;
    size_t room = (size_t)(limit - start) + 1;
    ParagraphShape shape = {.from = -1};
    shape.cuts.pen = kui_scratch(app, room * sizeof(*shape.cuts.pen));
    shape.cuts.scripted = kui_scratch(app, room * sizeof(*shape.cuts.scripted));
    shape.cuts.cut = kui_scratch(app, room * sizeof(*shape.cuts.cut));
    if (shape.cuts.pen == NULL || shape.cuts.scripted == NULL || shape.cuts.cut == NULL) {
        kui_scratch_release(app, mark);
        return;
    }
    do {
        int best = start;
        int cursor = start;
        uint64_t hash = 0, check = 0;
        int window = keep && limit - start > look ? look : 0;
        if (window > 0) {
            style.indent = lines->count == 0 ? app->text_indent : 0.0;
            line_hash(&style, text + start, breaks + start - breaks_from, window, &hash, &check);
            const KuiParagraph *known = paragraph_find(app, hash, check, window);
            if (known != NULL) {
                const int *next = (const int *)(known->widths + 1);
                lines->widths[lines->count] = known->widths[0];
                lines->starts[lines->count] = start;
                lines->ends[lines->count++] = start + next[1];
                start += next[0];
                continue;
            }
        }
        int line_start = start, part = parts ? shape_part(text, &shape, start, limit, 0) : limit;
        if (start < limit) paragraph_line(app, &shape, text, start, part, size);
        /* Without a width to fit, the line runs to the end of the paragraph. */
        if (max_width <= 0.0) best = cursor = limit;
        /* word-break: break-all makes every character boundary a break; overflow-wrap only
         * allows one inside a word when the line has no other break (CSS Text 3, 5.5). */
        bool break_all = app->text_word_break == 1;
        bool break_anywhere = app->text_overflow_wrap > 0 || break_all;
        while (cursor < limit) {
            int previous = cursor;
            cursor = next_utf8_offset(text, cursor, limit);
            /* libunibreak marks the final byte BEFORE a legal break. */
            char opportunity = breaks[cursor - 1 - breaks_from];
            bool space_break = mode == KUI_WHITE_SPACE_BREAK_SPACES &&
                               (text[cursor - 1] == ' ' || text[cursor - 1] == '\t');
            bool legal = cursor == limit || space_break || opportunity == LINEBREAK_ALLOWBREAK ||
                         opportunity == LINEBREAK_MUSTBREAK;
            if (legal && cursor != limit && !space_break && app->text_word_break == 2) {
                const char *next = text + cursor;
                if (is_cjk_codepoint(codepoint_before(text, cursor)) ||
                    is_cjk_codepoint(next_codepoint(&next)))
                    legal = false;
            }
            if (!legal && !break_anywhere) continue;
            int trimmed = !preserve || hang ? trim_line_end(text, start, cursor) : cursor;
            if (cursor > part) {
                part = shape_part(text, &shape, start, limit, cursor);
                paragraph_line(app, &shape, text, start, part, size);
            }
            double wrap_left = 0.0;
            double wrap_right = 0.0;
            line_wrap(wrap, max_width, (double)lines->count * line_h, &wrap_left, &wrap_right);
            double line_limit = max_width > 0.0
                                    ? max_width - wrap_left - wrap_right - (lines->count == 0 ? app->text_indent : 0.0)
                                    : 0.0;
            /* Layout keeps box widths in float, so a line measured to fit its own max-content
             * width can come back a few millionths of a pixel short; that must not wrap. */
            bool wide = false;
            if (line_limit > 0.0) {
                int plain = plainly_fits(&shape, start, trimmed, size, line_limit);
                wide = plain != 0 ? plain > 0
                                  : line_width(app, &shape, text, start, trimmed, size, false) > line_limit + 1e-3;
            }
            if (wide) {
                if (best > start) break;
                if (break_anywhere) {
                    best = previous > start ? previous : cursor;
                    break;
                }
                /* overflow-wrap: normal leaves the long word intact and
                 * lets it overflow until a legal break appears. */
                continue;
            }
            if (legal || break_all) best = cursor;
        }
        if (best <= start && start < limit) best = limit;
        int end = preserve ? best : trim_line_end(text, start, best);
        int measured_end = hang ? trim_line_end(text, start, end) : end;
        double width = line_width(app, &shape, text, start, measured_end, size, true);
        if (lines->count == 0) width += app->text_indent;
        lines->starts[lines->count] = start;
        lines->ends[lines->count] = end;
        lines->widths[lines->count++] = width;
        start = best;
        if (!preserve)
            while (start < limit && (text[start] == ' ' || text[start] == '\t')) start++;
        /* `cursor` is as far as the line read. */
        if (window > 0 && cursor - line_start + 32 < window && start - line_start < window) {
            int next = start - line_start, shown = end - line_start;
            paragraph_store(app, hash, check, 0, window, &(TextLines){&next, &shown, &width, 1}, 0);
        }
    } while (start < limit);
    /* As on iOS, a word does not stand alone in the last line: the one before it comes along. */
    int last = lines->count - 1;
    if (app->text_word_break == KUI_WORD_BREAK_FIT && !parts && wrap == NULL && last > first &&
        memchr(text + lines->starts[last], ' ', (size_t)(lines->ends[last] - lines->starts[last])) == NULL) {
        int from = lines->starts[last - 1], cut = lines->ends[last - 1];
        while (cut > from && text[cut - 1] != ' ') cut--;
        int kept = trim_line_end(text, from, cut);
        if (kept > from) {
            paragraph_line(app, &shape, text, whole, limit, size);
            double width = line_width(app, &shape, text, cut, lines->ends[last], size, true);
            if (width <= max_width + 1e-3) {
                lines->starts[last] = cut;
                lines->widths[last] = width;
                lines->ends[last - 1] = kept;
                lines->widths[last - 1] = line_width(app, &shape, text, from, kept, size, true);
                if (last - 1 == 0) lines->widths[0] += app->text_indent;
            }
        }
    }
    kui_scratch_release(app, mark);
}

/* Appends the kept lines of the paragraph at `from`, when there are any. */
static bool known_lines(KuiAppRec *app, uint64_t hash, uint64_t check, int length, int from, TextLines *lines) {
    const KuiParagraph *known = paragraph_find(app, hash, check, length);
    if (known == NULL) return false;
    const int *starts = (const int *)(known->widths + known->count), *ends = starts + known->count;
    memcpy(lines->widths + lines->count, known->widths, (size_t)known->count * sizeof(*known->widths));
    for (int i = 0; i < known->count; i++) {
        lines->starts[lines->count] = from + starts[i];
        lines->ends[lines->count++] = from + ends[i];
    }
    return true;
}

/* Breaks a text into `lines`, which holds room for them. */
static void break_lines(KuiAppRec *app, const char *text, int length, double size, double max_width, int mode,
                        const KuiWrap *wrap, TextLines *lines) {
    if (mode == KUI_WHITE_SPACE_PRE || mode == KUI_WHITE_SPACE_NOWRAP) max_width = 0.0;
    double line_h = wrap != NULL ? line_height(app, size) : 0.0;
    KuiScratchMark mark = kui_scratch_mark(app);
    /* Spans and floats tie a paragraph to its place in the text, so those texts are broken whole. */
    bool keep = length >= KUI_LONG_TEXT && app->text_span_count == 0 && wrap == NULL;
    ParagraphStyle style;
    char *breaks = NULL;
    uint64_t whole_hash = 0, whole_check = 0;
    if (keep) {
        /* A frame lays the same text out to measure, place the caret and draw. */
        style = paragraph_style(app, size, max_width, mode | 512);
        style.indent = app->text_indent;
        paragraph_hash(&style, text, length, &whole_hash, &whole_check);
        if (known_lines(app, whole_hash, whole_check, length, 0, lines)) return;
        style.mode = mode;
    } else {
        breaks = kui_scratch(app, (size_t)length + 1);
        if (breaks == NULL) return;
        kui_text_line_breaks(text, length, breaks);
    }
    int paragraph = 0;
    do {
        int limit = paragraph;
        int separator_end = length;
        while (limit < length) {
            unsigned char lead = (unsigned char)text[limit];
            if (lead < 0x80 && lead != '\n' && lead != '\r') { limit++; continue; }
            const char *cursor = text + limit;
            uint32_t cp = next_codepoint(&cursor);
            if (cp == '\n' || cp == '\r' || cp == 0x2028 || cp == 0x2029) {
                separator_end = (int)(cursor - text);
                if (cp == '\r' && separator_end < length && text[separator_end] == '\n')
                    separator_end++;
                break;
            }
            limit = (int)(cursor - text);
        }
        if (!keep) {
            break_paragraph(app, text, paragraph, limit, breaks, 0, size, max_width, mode, line_h, wrap, lines);
        } else {
            int bytes = limit - paragraph, first = lines->count;
            uint64_t hash, check;
            style.indent = first == 0 ? app->text_indent : 0.0;
            paragraph_hash(&style, text + paragraph, bytes, &hash, &check);
            if (!known_lines(app, hash, check, bytes, paragraph, lines)) {
                KuiScratchMark own = kui_scratch_mark(app);
                breaks = kui_scratch(app, (size_t)bytes + 1);
                if (breaks == NULL) break;
                kui_text_line_breaks(text + paragraph, bytes, breaks);
                break_paragraph(app, text, paragraph, limit, breaks, paragraph, size, max_width, mode, line_h, NULL, lines);
                kui_scratch_release(app, own);
                if (lines->count > first) paragraph_store(app, hash, check, paragraph, bytes, lines, first);
            }
        }
        if (limit == length) break;
        paragraph = separator_end;
    } while (paragraph <= length);
    if (keep && lines->count > 0) paragraph_store(app, whole_hash, whole_check, 0, length, lines, 0);
    kui_scratch_release(app, mark);
}

/* The width of a text on one line. A long one is kept like a paragraph. */
static double single_line_width(KuiAppRec *app, const char *text, int length, double size) {
    if (length < KUI_LONG_TEXT || app->text_span_count > 0) return measure_range(app, text, length, size);
    ParagraphStyle style = paragraph_style(app, size, -1.0, -1);
    uint64_t hash, check;
    paragraph_hash(&style, text, length, &hash, &check);
    const KuiParagraph *known = paragraph_find(app, hash, check, length);
    if (known != NULL) return known->widths[0];
    int start = 0, end = length;
    double width = measure_range(app, text, length, size);
    paragraph_store(app, hash, check, 0, length, &(TextLines){&start, &end, &width, 1}, 0);
    return width;
}

static uint64_t measure_hash(const char *text, double size) {
    return kui_hash_bytes((uint64_t)llround(size * 64.0) + 1, text, strlen(text));
}

static bool measure_cached(KuiAppRec *app, const char *text, double size, double max_width, int mode,
                           double *width, double *height) {
    if (app->text_span_count > 0) return false;
    uint64_t hash = measure_hash(text, size);
    for (int entry_index = 0; entry_index < app->measure_capacity; entry_index++) {
        if (app->measure_hashes[entry_index] != hash) continue;
        KuiMeasureCache *entry = &app->measure_cache[entry_index];
        if (entry->used && entry->size == size &&
            entry->font_weight == font_weight(app) && entry->font_face == app->text_face &&
            entry->max_width == max_width && entry->line_height == app->text_line_height &&
            entry->strut_size == app->text_strut_size &&
            entry->strut_line_height == app->text_strut_line_height &&
            entry->features == app->text_features &&
            entry->letter_spacing == app->text_letter_spacing &&
            entry->word_spacing == app->text_word_spacing &&
            entry->text_indent == app->text_indent && entry->white_space == mode &&
            entry->overflow_wrap == app->text_overflow_wrap && entry->word_break == app->text_word_break &&
            entry->scale == layout_density(app) && strcmp(entry->text, text) == 0) {
            *width = entry->width;
            *height = entry->height;
            app->measure_hits++;
            return true;
        }
    }
    app->measure_misses++;
    return false;
}

static void measure_store(KuiAppRec *app, const char *text, double size, double max_width, int mode,
                          double width, double height) {
    if (app->text_span_count > 0) return;
    size_t length = strlen(text);
    /* The ring's storage grows as the ring reaches it; the slots past it are the unused ones. */
    if (app->measure_next >= app->measure_capacity) {
        int capacity = app->measure_capacity > 0 ? app->measure_capacity * 2 : 16;
        if (capacity > KUI_MEASURE_CACHE_SLOTS) capacity = KUI_MEASURE_CACHE_SLOTS;
        uint64_t *hashes = realloc(app->measure_hashes, (size_t)capacity * sizeof(*hashes));
        if (hashes == NULL) return;
        app->measure_hashes = hashes;
        KuiMeasureCache *grown = realloc(app->measure_cache, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) return;
        memset(hashes + app->measure_capacity, 0, (size_t)(capacity - app->measure_capacity) * sizeof(*hashes));
        memset(grown + app->measure_capacity, 0, (size_t)(capacity - app->measure_capacity) * sizeof(*grown));
        app->measure_cache = grown;
        app->measure_capacity = capacity;
    }
    KuiMeasureCache *entry = &app->measure_cache[app->measure_next];
    if (entry->text_capacity <= length) {
        char *grown = realloc(entry->text, length + 1);
        if (grown == NULL) return;
        entry->text = grown;
        entry->text_capacity = length + 1;
    }
    app->measure_hashes[app->measure_next] = measure_hash(text, size);
    app->measure_next = (app->measure_next + 1) % KUI_MEASURE_CACHE_SLOTS;
    entry->used = true;
    entry->size = size;
    entry->font_weight = font_weight(app);
    entry->font_face = app->text_face;
    entry->max_width = max_width;
    entry->line_height = app->text_line_height;
    entry->strut_size = app->text_strut_size;
    entry->strut_line_height = app->text_strut_line_height;
    entry->features = app->text_features;
    entry->letter_spacing = app->text_letter_spacing;
    entry->word_spacing = app->text_word_spacing;
    entry->text_indent = app->text_indent;
    entry->white_space = mode;
    entry->overflow_wrap = app->text_overflow_wrap;
    entry->word_break = app->text_word_break;
    entry->scale = layout_density(app);
    memcpy(entry->text, text, length + 1);
    entry->width = width;
    entry->height = height;
}

static void measure_width_mode(KuiAppRec *app, const char *text, double size, double max_width, int mode,
                               const KuiWrap *wrap, double *width, double *height) {
    if (text == NULL) text = "";
    if (max_width <= 0.0) max_width = 0.0;
    /* Floats change the lines of a node, so a node with floats is measured fresh and not cached. */
    bool floated = wrap != NULL && (wrap->left > 0.0f || wrap->right > 0.0f);
    int length = (int)strlen(text);
    /* A long text keeps its paragraphs instead of one entry for each of its versions. */
    bool kept = !floated && length < KUI_LONG_TEXT;
    if (kept && measure_cached(app, text, size, max_width, mode, width, height)) return;
    KuiScratchMark mark = kui_scratch_mark(app);
    double max_line = 0.0;
    int count = 0;
    TextLines lines;
    if (set_size(app, size)) {
        const char *shown = text;
        if (collapses_whitespace(mode)) {
            char *normalized = kui_scratch(app, (size_t)length + 1);
            if (normalized != NULL) length = normalize_whitespace(text, mode, normalized, NULL);
            else length = 0;
            shown = normalized != NULL ? normalized : "";
        }
        if (lines_reserve(app, &lines, length)) {
            break_lines(app, shown, length, size, max_width, mode, floated ? wrap : NULL, &lines);
            count = lines.count;
        }
        for (int i = 0; i < count; i++) {
            if (lines.widths[i] > max_line) max_line = lines.widths[i];
        }
    }
    kui_scratch_release(app, mark);
    *width = max_line;
    *height = (double)((count > 0 ? count : 1) * line_height(app, size));
    if (kept) measure_store(app, text, size, max_width, mode, *width, *height);
}

void kui_text_measure_width(KuiAppRec *app, const char *text, double size, double max_width,
                            double *width, double *height) {
    measure_width_mode(app, text, size, max_width, KUI_WHITE_SPACE_NATIVE, NULL, width, height);
}

void kui_text_measure_node_width(KuiAppRec *app, const KuiNodeRec *node, double max_width,
                                 double *width, double *height) {
    double saved = app->text_line_height;
    int saved_features = app->text_features;
    double saved_spacing = app->text_letter_spacing;
    double saved_word_spacing = app->text_word_spacing;
    double saved_text_indent = app->text_indent;
    int saved_weight = app->text_font_weight;
    int saved_italic = app->text_italic;
    int saved_wrap = app->text_overflow_wrap;
    int saved_break = app->text_word_break;
    app->text_overflow_wrap = node->style.overflow_wrap;
    app->text_word_break = node->style.word_break;
    app->text_line_height = node->style.line_height;
    TextStrut strut = text_strut_enter(app, node);
    app->text_features = kui_text_features(&node->style);
    app->text_letter_spacing = node->style.letter_spacing;
    app->text_word_spacing = node->style.word_spacing;
    app->text_indent = node->style.text_indent;
    app->text_font_weight = node->style.font_weight;
    app->text_italic = node->style.italic;
    if (node->style.vertical_lr) {
        *width = line_height(app, node->style.font_size);
        *height = measure_range(app, node->text, (int)strlen(node->text), node->style.font_size);
    } else if (node->span_count > 0 && !node->secure) {
        int length = (int)strlen(node->text);
        int *map = NULL;
        KuiScratchMark mark = kui_scratch_mark(app);
        if (collapses_whitespace(node->style.white_space)) {
            char *normalized = kui_scratch(app, (size_t)length + 1);
            map = kui_scratch(app, ((size_t)length + 1) * sizeof(*map));
            if (normalized != NULL && map != NULL)
                length = normalize_whitespace(node->text, node->style.white_space, normalized, map);
        }
        KuiTextSpan spans[KUI_TEXT_SPAN_CAP];
        app->text_span_count = map_node_spans(app, node, map, length, spans);
        app->text_spans = spans;
        measure_width_mode(app, node->text, node->style.font_size, max_width,
                           node->style.white_space, &node->style.wrap, width, height);
        app->text_spans = NULL;
        app->text_span_count = 0;
        kui_scratch_release(app, mark);
    } else {
        measure_width_mode(app, node->text, node->style.font_size, max_width,
                           node->style.white_space, &node->style.wrap, width, height);
    }
    if (node->style.line_limit > 0 && !node->style.vertical_lr)
        *height = fmin(*height, node->style.line_limit * (double)line_height(app, node->style.font_size));
    text_strut_leave(app, strut);
    app->text_line_height = saved;
    app->text_features = saved_features;
    app->text_letter_spacing = saved_spacing;
    app->text_word_spacing = saved_word_spacing;
    app->text_indent = saved_text_indent;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
    app->text_overflow_wrap = saved_wrap;
    app->text_word_break = saved_break;
}

/* The face for a CSS font-family list: a font the app loaded, by its own name, or a generic family. */
static int face_named(KuiAppRec *app, const char *families, bool italic) {
    static const struct { const char *name; int family; } generic[] = {
        {"monospace", 5}, {"ui-monospace", 5}, {"serif", 2}, {"sans-serif", 3}, {"system-ui", 4},
        {"ui-sans-serif", 4}, {"-apple-system", 4}, {"ui-rounded", 6}};
    while (*families != '\0') {
        families += strspn(families, " \t\r\n,'\"");
        size_t length = strcspn(families, ",'\"");
        while (length > 0 && families[length - 1] == ' ') length--;
        int upright = -1;
        for (int slot = KUI_FONT_SLOT_FIRST; length > 0 && slot < KUI_FONT_SLOT_FIRST + KUI_FONT_SLOT_COUNT; slot++) {
            const char *name = app->faces[slot] != NULL ? app->faces[slot]->family_name : NULL;
            if (name == NULL || strlen(name) != length || SDL_strncasecmp(name, families, length) != 0) continue;
            if (app->face_italic[slot] == italic) return slot;
            if (upright < 0) upright = slot;
        }
        if (upright >= 0) return upright;
        for (size_t i = 0; length > 0 && i < sizeof(generic) / sizeof(generic[0]); i++)
            if (strlen(generic[i].name) == length && SDL_strncasecmp(generic[i].name, families, length) == 0)
                return kui_family_face_for(app, generic[i].family, italic);
        families += strcspn(families, ",");
    }
    return kui_family_face_for(app, 0, italic);
}

static KuiTextOutline outline_in(KuiAppRec *app, const char *text, double size, int text_face, int weight,
                                 bool italic, double letter_spacing) {
    KuiTextOutline out = {0};
    int saved_face = app->text_face, saved_weight = app->text_font_weight, saved_italic = app->text_italic;
    int saved_spans = app->text_span_count;
    int saved_features = app->text_features, saved_vertical = app->text_vertical;
    double saved_spacing = app->text_letter_spacing, saved_word_spacing = app->text_word_spacing;
    /* The shaper counts in 64ths of a point, too coarse for the tiny units some drawings use. */
    int shaped = (int)fmin(fmax(round(size), 24.0), 200.0);
    app->text_font_weight = weight;
    app->text_italic = italic;
    app->text_face = text_face;
    app->text_span_count = 0;
    app->text_features = 0;
    app->text_vertical = false;
    app->text_letter_spacing = letter_spacing * shaped / size;
    app->text_word_spacing = 0.0;
    KuiOutlineSink sink = {.out = &out, .scale = (float)(size / shaped)};
    double width = 0.0;
    app->text_sink = &sink;
    shape_text(app, text, 0, (int)strlen(text), shaped, 0.0, 0.0, 0, NULL, 0, NULL, NULL, &width);
    app->text_sink = NULL;
    FT_Face face = app->faces[app->text_face];
    if (face != NULL && face->units_per_EM > 0) {
        out.ascent = (float)(face->ascender * size / face->units_per_EM);
        out.descent = (float)(-face->descender * size / face->units_per_EM);
        if (FT_Load_Char(face, 'x', FT_LOAD_NO_SCALE | FT_LOAD_NO_BITMAP) == 0)
            out.x_height = (float)(face->glyph->metrics.horiBearingY * size / face->units_per_EM);
    }
    /* CSS puts letter spacing after every letter, the last one too, and an anchored text counts it. */
    out.width = (float)(width * size / shaped);
    app->text_face = saved_face;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
    app->text_span_count = saved_spans;
    app->text_features = saved_features;
    app->text_vertical = saved_vertical;
    app->text_letter_spacing = saved_spacing;
    app->text_word_spacing = saved_word_spacing;
    return out;
}

KuiTextOutline kui_text_outline(KuiAppRec *app, const char *text, double size, const char *families, int weight,
                                bool italic, double letter_spacing) {
    int saved_weight = app->text_font_weight;
    app->text_font_weight = weight;
    int face = face_named(app, families, italic);
    app->text_font_weight = saved_weight;
    return outline_in(app, text, size, face, weight, italic, letter_spacing);
}

void kui_text_extent(KuiAppRec *app, const char *text, double size, int family, int weight, bool italic, double out[7]) {
    int saved_weight = app->text_font_weight;
    app->text_font_weight = weight;
    int face = kui_family_face_for(app, family, italic);
    app->text_font_weight = saved_weight;
    KuiTextOutline shape = outline_in(app, text, size, face, weight, italic, 0.0);
    double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
    for (int i = 0; i + 3 < shape.count;) {
        int points = shape.points[i] == KUI_OUTLINE_CURVE ? 3 : 1;
        for (int p = 0; p < points && i + 3 + p * 2 < shape.count; p++) {
            double x = shape.points[i + 2 + p * 2], y = shape.points[i + 3 + p * 2];
            left = fmin(left, x);
            right = fmax(right, x);
            top = fmin(top, y);
            bottom = fmax(bottom, y);
        }
        i += 2 + points * 2;
    }
    if (left > right) left = top = right = bottom = 0.0;
    double all[7] = {shape.ascent, shape.descent, shape.x_height, left, top, right, bottom};
    memcpy(out, all, sizeof(all));
    free(shape.points);
}

void kui_text_glyph_outline(KuiAppRec *app, int face_index, unsigned int glyph_id, int size64, double per_point,
                            KuiTextOutline *out) {
    KuiOutlineSink sink = {.out = out, .scale = (float)per_point};
    KuiOutlineSink *saved = app->text_sink;
    app->text_sink = &sink;
    sink_glyph(app, face_index, glyph_id, size64, 0.0, 0.0);
    app->text_sink = saved;
    FT_Face face = app->faces[face_index];
    if (FT_IS_SCALABLE(face) && face->units_per_EM > 0 &&
        FT_Load_Glyph(face, glyph_id, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) == 0)
        out->width = (float)(face->glyph->advance.x * (size64 / 64.0) / face->units_per_EM * per_point);
}

/* Width of one unwrapped line in a font family. The family, weight and italic are the caller's, and
 * the text state the layout uses (spacing, indent, face) is set aside for the measure, so the width
 * depends on those three alone. */
double kui_text_measure_line(KuiAppRec *app, const char *text, double size, int family, int weight, bool italic) {
    int saved_face = app->text_face;
    int saved_weight = app->text_font_weight;
    int saved_italic = app->text_italic;
    int saved_features = app->text_features;
    double saved_spacing = app->text_letter_spacing;
    double saved_word_spacing = app->text_word_spacing;
    double saved_text_indent = app->text_indent;
    app->text_face = kui_family_face_for(app, family, italic);
    app->text_font_weight = weight;
    app->text_italic = italic;
    app->text_features = 0;
    app->text_letter_spacing = 0.0;
    app->text_word_spacing = 0.0;
    app->text_indent = 0.0;
    double width = 0.0;
    double height = 0.0;
    measure_width_mode(app, text, size, 0.0, KUI_WHITE_SPACE_PRE, NULL, &width, &height);
    app->text_face = saved_face;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
    app->text_features = saved_features;
    app->text_letter_spacing = saved_spacing;
    app->text_word_spacing = saved_word_spacing;
    app->text_indent = saved_text_indent;
    return width;
}

int kui_text_emit_wrapped(KuiAppRec *app, const char *text, double size, double x, double y,
                          double max_width, uint32_t color, KuiQuad *out, int max_quads) {
    KuiScratchMark mark = kui_scratch_mark(app);
    int length = (int)strlen(text);
    TextLines lines;
    int produced = 0;
    if (lines_reserve(app, &lines, length))
        break_lines(app, text, length, size, max_width, KUI_WHITE_SPACE_NATIVE, NULL, &lines);
    for (int i = 0; i < lines.count && produced < max_quads; i++) {
        produced += shape_line(app, text, lines.starts[i], lines.ends[i], size, x,
                               y + (double)(i * line_height(app, size)), color,
                               out + produced, max_quads - produced, NULL);
    }
    kui_scratch_release(app, mark);
    return produced;
}

void kui_text_measure(KuiAppRec *app, const char *text, double size, double *width, double *height) {
    if (text == NULL) text = "";
    int length = (int)strlen(text);
    if (length < KUI_LONG_TEXT && measure_cached(app, text, size, -1.0, KUI_WHITE_SPACE_NATIVE, width, height)) return;
    *width = single_line_width(app, text, length, size);
    *height = (double)line_height(app, size);
    if (length < KUI_LONG_TEXT) measure_store(app, text, size, -1.0, KUI_WHITE_SPACE_NATIVE, *width, *height);
}

static float color_component(uint32_t rgba, int shift) {
    return (float)((rgba >> shift) & 0xFF) / 255.0f;
}

bool kui_text_is_rtl(const char *text) {
    /* Only a character that needs reordering can make a text right to left. */
    const char *cursor = text;
    bool possible = false;
    while (*cursor != '\0' && !possible) {
        if ((unsigned char)*cursor < 0xD6) cursor++;
        else possible = needs_bidi(fribidi_get_bidi_type((FriBidiChar)next_codepoint(&cursor)));
    }
    if (!possible) return false;
    size_t room = strlen(text);
    FriBidiChar *unicode = malloc(room * (sizeof(FriBidiChar) + sizeof(FriBidiCharType) + sizeof(FriBidiLevel)));
    if (unicode == NULL) return false;
    FriBidiCharType *types = (FriBidiCharType *)(unicode + room);
    FriBidiLevel *levels = (FriBidiLevel *)(types + room);
    int length = 0;
    cursor = text;
    while (*cursor != '\0') {
        uint32_t cp = next_codepoint(&cursor);
        if (cp == 0) break;
        unicode[length++] = (FriBidiChar)cp;
    }
    fribidi_get_bidi_types(unicode, length, types);
    FriBidiParType base = FRIBIDI_PAR_ON;
    bool resolved = length > 0 && fribidi_get_par_embedding_levels(types, length, &base, levels) != 0;
    free(unicode);
    return resolved && FRIBIDI_IS_RTL(base) != 0;
}

void kui_text_label_measure(KuiAppRec *app, const KuiNodeRec *node, const char *text, double *width, double *height) {
    double saved = app->text_line_height, saved_spacing = app->text_letter_spacing;
    double saved_word_spacing = app->text_word_spacing;
    int saved_weight = app->text_font_weight, saved_italic = app->text_italic;
    TextStrut strut = text_strut_enter(app, node);
    app->text_strut_size = app->text_strut_line_height = 0.0;
    app->text_line_height = node->style.line_height;
    app->text_letter_spacing = node->style.letter_spacing;
    app->text_word_spacing = node->style.word_spacing;
    app->text_font_weight = node->style.font_weight;
    app->text_italic = node->style.italic;
    kui_text_measure(app, text, node->style.font_size, width, height);
    text_strut_leave(app, strut);
    app->text_line_height = saved;
    app->text_letter_spacing = saved_spacing;
    app->text_word_spacing = saved_word_spacing;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
}

int kui_text_emit(KuiAppRec *app, const char *text, double size, double x, double y, uint32_t color,
                  KuiQuad *out, int max_quads) {
    if (text == NULL || out == NULL || max_quads <= 0) return 0;
    return shape_line(app, text, 0, (int)strlen(text), size, x, y, color, out, max_quads, NULL);
}

/* Uploads the glyphs drawn since the last frame in the frame's own command buffer, ahead of its
 * draws. The queue runs it after earlier frames' reads of the atlas, so nothing waits for the GPU: a
 * fence wait here used to stall a frame for several milliseconds whenever a list scrolled new
 * text into view. */
static void draw_glyph(KuiAppRec *app, int face, unsigned int glyph_id, double size, double x, double y, uint32_t color,
                       const char *text, const float clip[4]) {
    int saved_weight = app->text_font_weight, saved_italic = app->text_italic;
    app->text_font_weight = 400;
    app->text_italic = 0;
    int size64 = (int)llround(fmax(size, 1.0) * 64.0);
    if (app->faces[face] != NULL && set_size64(app, size64)) {
        double density = face_density(app, app->faces[face]), scale = density > 0.0 ? density : 1.0;
        /* As in a line of text: parts of a pixel across, and whole pixels down. */
        double eighth = floor(x * density * 8.0 + 0.5), anchor = floor(eighth / 8.0);
        KuiGlyph *glyph = glyph_get(app, size64, face, glyph_id, 0, (int)(eighth - anchor * 8.0), color);
        KuiQuad *quad = glyph != NULL && glyph->width > 0 && glyph->height > 0 ? kui_next_quad(app, clip) : NULL;
        if (quad != NULL) {
            quad->kind = 6;
            quad->x = (float)(anchor / scale + glyph->bearing_x / glyph->raster_scale);
            quad->y = (float)(floor(y * density + 0.5) / scale - glyph->bearing_y / glyph->raster_scale);
            quad->w = (float)(glyph->width / glyph->raster_scale);
            quad->h = (float)(glyph->height / glyph->raster_scale);
            quad->u0 = glyph->u0; quad->v0 = glyph->v0;
            quad->u1 = glyph->u1; quad->v1 = glyph->v1;
            for (int c = 0; c < 4; c++) quad->color[c] = glyph->colored && c < 3 ? 1.0f : color_component(color, 24 - c * 8);
            if (glyph->colored) quad->points[2] = 1.0f;
            if (app->pdf != NULL) kui_pdf_glyph(app, quad, face, glyph_id, size64, x, y, text, (int)strlen(text));
        }
    }
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
}

void kui_text_glyph_draw(KuiAppRec *app, int family, unsigned int glyph_id, double size, double x, double y,
                         uint32_t color, const float clip[4]) {
    draw_glyph(app, kui_family_face(app, family), glyph_id, size, x, y, color, "", clip);
}

void kui_text_letter_draw(KuiAppRec *app, uint32_t codepoint, double size, double x, double y, uint32_t color,
                          const float clip[4]) {
    int face = face_for_preferred(app, 0, codepoint);
    char text[8] = {0};
    SDL_UCS4ToUTF8(codepoint, text);
    if (face >= 0 && app->faces[face] != NULL)
        draw_glyph(app, face, FT_Get_Char_Index(app->faces[face], codepoint), size, x, y, color, text, clip);
}

bool kui_text_flush(KuiAppRec *app, SDL_GPUCommandBuffer *command) {
    if (command == NULL) return false;
    if (app == NULL || app->atlas_staged_count == 0 || app->atlas_texture == NULL) {
        return true;
    }
    app->render_allocs++;
    SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(app->gpu,
        &(SDL_GPUTransferBufferCreateInfo){
            .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
            .size = (Uint32)app->atlas_staged_bytes,
        });
    if (transfer == NULL) {
        return false;
    }
    unsigned char *mapped = SDL_MapGPUTransferBuffer(app->gpu, transfer, false);
    if (mapped == NULL) {
        SDL_ReleaseGPUTransferBuffer(app->gpu, transfer);
        return false;
    }
    memcpy(mapped, app->atlas_staging, app->atlas_staged_bytes);
    SDL_UnmapGPUTransferBuffer(app->gpu, transfer);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(command);
    for (int i = 0; i < app->atlas_staged_count; i++) {
        const struct KuiAtlasGlyph *glyph = &app->atlas_staged[i];
        SDL_UploadToGPUTexture(copy,
                               &(SDL_GPUTextureTransferInfo){.transfer_buffer = transfer,
                                                             .offset = (Uint32)glyph->offset,
                                                             .pixels_per_row = (Uint32)glyph->w,
                                                             .rows_per_layer = (Uint32)glyph->h},
                               &(SDL_GPUTextureRegion){.texture = app->atlas_texture,
                                                       .x = (Uint32)glyph->x,
                                                       .y = (Uint32)glyph->y,
                                                       .w = (Uint32)glyph->w,
                                                       .h = (Uint32)glyph->h,
                                                       .d = 1},
                               false);
    }
    SDL_EndGPUCopyPass(copy);
    app->atlas_uploads++;
    /* SDL keeps the buffer alive until the command buffer that reads it completes. */
    SDL_ReleaseGPUTransferBuffer(app->gpu, transfer);
    atlas_staged_clear(app);
    /* A new screen draws hundreds of glyphs at once; the frames after it draw a few. */
    if (app->atlas_staging_size > 256 * 1024) {
        free(app->atlas_staging);
        app->atlas_staging = NULL;
        app->atlas_staging_size = 0;
    }
    return true;
}

double kui_text_caret_offset(KuiAppRec *app, const char *text, double size, int index) {
    if (text == NULL) return 0.0;
    int length = (int)strlen(text);
    if (index < 0) index = 0;
    if (index > length) index = length;
    while (index > 0 && ((unsigned char)text[index] & 0xC0) == 0x80) index--;
    KuiScratchMark mark = kui_scratch_mark(app);
    TextGeometry geometry;
    shape_line(app, text, 0, length, size, 0, 0, 0, NULL, 0, &geometry);
    double offset = geometry_caret(&geometry, index);
    kui_scratch_release(app, mark);
    return offset;
}

int kui_text_index_at_offset(KuiAppRec *app, const char *text, double size, double x) {
    if (text == NULL) return 0;
    KuiScratchMark mark = kui_scratch_mark(app);
    TextGeometry geometry;
    shape_line(app, text, 0, (int)strlen(text), size, 0, 0, 0, NULL, 0, &geometry);
    int index = geometry_index(&geometry, x);
    kui_scratch_release(app, mark);
    return index;
}

/* Measurement, painting and the editing oracle share these line boundaries.
 * Indices crossing the ABI are UTF-8 byte offsets in the original text. The arrays are scratch memory:
 * whoever lays a node out marks first and releases when done. */
typedef struct NodeTextLayout {
    const char *text;
    const int *source; /* the source offset of each byte, or NULL when they are the same */
    TextLines lines;
    double size;
    int length;
    double x;
    double y;
    double width;
    double height;
    KuiTextSpan spans[KUI_TEXT_SPAN_CAP];
    int span_count;
    /* More lines follow than the node may show. */
    bool shortened;
} NodeTextLayout;

static int display_index(const NodeTextLayout *layout, int source);

static void layout_lines(KuiAppRec *app, const KuiNodeRec *node, NodeTextLayout *layout) {
    if (!lines_reserve(app, &layout->lines, layout->length)) return;
    if (node->kind == KUI_INPUT && !node->multiline) {
        layout->lines.count = 1;
        layout->lines.starts[0] = 0;
        layout->lines.ends[0] = layout->length;
        layout->lines.widths[0] = single_line_width(app, layout->text, layout->length, layout->size);
    } else {
        int mode = node->kind == KUI_INPUT ? KUI_WHITE_SPACE_PRE_WRAP : node->style.white_space;
        int saved_wrap = app->text_overflow_wrap;
        int saved_break = app->text_word_break;
        app->text_overflow_wrap = node->style.overflow_wrap;
        app->text_word_break = node->style.word_break;
        const KuiWrap *wrap = &node->style.wrap;
        bool floated = node->kind != KUI_INPUT && (wrap->left > 0.0f || wrap->right > 0.0f);
        break_lines(app, layout->text, layout->length, layout->size, layout->width, mode,
                    floated ? wrap : NULL, &layout->lines);
        int limit = node->kind == KUI_INPUT ? 0 : node->style.line_limit;
        if (limit > 0 && layout->lines.count > limit) {
            layout->lines.count = limit;
            layout->shortened = true;
        }
        app->text_overflow_wrap = saved_wrap;
        app->text_word_break = saved_break;
    }
}

/* Painting, pointer hits, selections and the IME rectangle use the same viewport. */
/* Ten points, or less when one line only just fits, as the placeholder does. */
double kui_field_top(const KuiNodeRec *node, double line) {
    /* A field that grows keeps the room it has around its first line. */
    double height = kui_field_grows(node) && node->style.min_height > 0.0 ? node->style.min_height : node->h;
    return node->style.gutter_width > 0.0 ? 4.0 : fmin(10.0, fmax(0.0, (height - line) * 0.5));
}

/* A field of many lines with no height but a greatest one is as tall as its text. */
bool kui_field_grows(const KuiNodeRec *node) {
    return node->kind == KUI_INPUT && node->multiline && node->style.height <= 0.0 && node->style.max_height > 0.0;
}

static void layout_follow_caret(const KuiNodeRec *node, NodeTextLayout *layout, int caret) {
    if (node->kind != KUI_INPUT) return;
    if (!node->multiline) {
        layout->x = node->x + kui_input_inset(node, 0) - node->text_scroll_x;
        return;
    }
    double top = kui_field_top(node, layout->height);
    if (node->text_scroll_held) {
        layout->y = node->y + top - node->text_scroll_y;
        return;
    }
    /* Outside a frame no offset is held, so the caret's line decides. */
    int line = 0;
    while (line + 1 < layout->lines.count && caret >= layout->lines.starts[line + 1]) line++;
    double viewport = fmax(layout->height, node->h - 2.0 * top);
    double shift = fmax(0.0, (line + 1) * layout->height - viewport);
    layout->y = node->y + top - shift;
}

static void node_text_layout(KuiAppRec *app, const KuiNodeRec *node, NodeTextLayout *layout) {
    int mode = node->kind == KUI_INPUT ? (node->multiline ? KUI_WHITE_SPACE_PRE_WRAP : KUI_WHITE_SPACE_NATIVE)
                                       : node->style.white_space;
    layout->size = node->style.font_size;
    layout->height = (double)line_height(app, layout->size);
    layout->length = 0;
    layout->shortened = false;
    layout->text = "";
    layout->source = NULL;
    size_t room = strlen(node->text) + 1;
    if (node->secure) {
        /* Each code point shows as a bullet, three bytes of UTF-8. */
        char *text = kui_scratch(app, 3 * room);
        int *source = kui_scratch(app, 3 * room * sizeof(*source));
        if (text != NULL && source != NULL) {
            const char *cursor = node->text;
            while (*cursor) {
                for (int i = 0; i < 3; i++) {
                    source[layout->length] = (int)(cursor - node->text);
                    text[layout->length++] = "•"[i];
                }
                next_codepoint(&cursor);
            }
            source[layout->length] = (int)(cursor - node->text);
            text[layout->length] = '\0';
            layout->text = text;
            layout->source = source;
        }
    } else if (collapses_whitespace(mode)) {
        char *text = kui_scratch(app, room);
        int *source = kui_scratch(app, room * sizeof(*source));
        if (text != NULL && source != NULL) {
            layout->length = normalize_whitespace(node->text, mode, text, source);
            layout->text = text;
            layout->source = source;
        }
    } else {
        layout->text = node->text;
        layout->length = (int)room - 1;
    }
    layout->x = node->x + node->style.padding[kui_mirror_side(node, 0)];
    layout->y = node->y + node->style.padding[1];
    layout->width = fmax(0.0, node->w - node->style.padding[0] - node->style.padding[2]);
    if (node->kind == KUI_INPUT) {
        /* The field's own padding, not a fixed inset: a design that asks for 16 px gets its text — and
         * its caret — at 16 px, which is where the browser puts them. Ten points is the floor for a
         * field that sets no padding at all. */
        double pad_left = kui_input_inset(node, 0);
        double pad_right = kui_input_inset(node, 2);
        layout->x = node->x + pad_left;
        layout->y = node->multiline ? node->y + kui_field_top(node, layout->height) : node->y + (node->h - layout->height) * 0.5;
        layout->width = fmax(0.0, node->w - pad_left - pad_right);
        if (node->multiline && node->style.gutter_width > 0.0) {
            /* The gutter holds the line numbers; the text starts 4 points past it, as in CodeMirror. */
            layout->x = node->x + node->style.gutter_width + 4.0;
            layout->y = node->y + 4.0;
            layout->width = fmax(0.0, node->w - node->style.gutter_width - 14.0);
        }
    }
    layout->span_count = map_node_spans(app, node, layout->source, layout->length, layout->spans);
    app->text_spans = layout->spans;
    app->text_span_count = layout->span_count;
    layout_lines(app, node, layout);
    layout_follow_caret(node, layout, display_index(layout, node->caret_index));
}

/* CSS puts a field's text inside its border and padding. A field that sets no padding gets ten points. */
double kui_input_inset(const KuiNodeRec *node, int side) {
    const KuiStyle *style = &node->style;
    side = kui_mirror_side(node, side);
    bool set = side == 0 ? style->explicit_left : style->explicit_right;
    if (!set && style->padding[side] <= 0.0) return 10.0;
    return style->padding[side] + style->border[side];
}

static double node_line_x(const KuiNodeRec *node, const NodeTextLayout *layout, int line) {
    double left = 0.0;
    double right = 0.0;
    line_wrap(&node->style.wrap, layout->width, (double)line * layout->height, &left, &right);
    int align = kui_mirror_text_align(node);
    double available = fmax(0.0, layout->width - left - right);
    double extra = fmax(0.0, available - layout->lines.widths[line]);
    if (align == 1) return layout->x + left + extra * 0.5;
    if (align == 2) return layout->x + left + extra;
    return layout->x + left;
}
static double node_line_indent_x(const KuiAppRec *app, const KuiNodeRec *node,
                                  const NodeTextLayout *layout, int line) {
    return node_line_x(node, layout, line) + (line == 0 ? app->text_indent : 0.0);
}


static int display_index(const NodeTextLayout *layout, int source) {
    int index = 0;
    if (layout->source == NULL) {
        index = source < 0 ? 0 : source < layout->length ? source : layout->length;
    } else {
        /* The last byte that comes from `source` or from before it. */
        int high = layout->length;
        while (index < high) {
            int middle = index + (high - index + 1) / 2;
            if (layout->source[middle] <= source) index = middle;
            else high = middle - 1;
        }
    }
    while (index > 0 && ((unsigned char)layout->text[index] & 0xC0) == 0x80) index--;
    return index;
}

static double line_offset(KuiAppRec *app, const NodeTextLayout *layout, int line, int index) {
    int start = layout->lines.starts[line];
    int end = layout->lines.ends[line];
    if (index < start) index = start;
    if (index > end) index = end;
    KuiScratchMark mark = kui_scratch_mark(app);
    TextGeometry geometry;
    shape_line(app, layout->text, start, end, layout->size, 0, 0, 0, NULL, 0, &geometry);
    double offset = geometry_caret(&geometry, index);
    kui_scratch_release(app, mark);
    return offset;
}

static void node_text_layout(KuiAppRec *app, const KuiNodeRec *node, NodeTextLayout *layout);

/* The height of a field that grows, with its padding and border, when it is `width` wide outside. */
double kui_field_height(KuiAppRec *app, KuiNodeRec *node, double width) {
    double saved = app->text_line_height, saved_spacing = app->text_letter_spacing;
    int saved_weight = app->text_font_weight, saved_italic = app->text_italic, saved_features = app->text_features;
    double shown = node->w;
    app->text_line_height = node->style.line_height;
    TextStrut strut = text_strut_enter(app, node);
    app->text_features = kui_text_features(&node->style);
    app->text_letter_spacing = node->style.letter_spacing;
    app->text_font_weight = node->style.font_weight;
    app->text_italic = node->style.italic;
    KuiScratchMark mark = kui_scratch_mark(app);
    node->w = width;
    NodeTextLayout layout;
    node_text_layout(app, node, &layout);
    node->w = shown;
    int lines = layout.lines.count > 1 ? layout.lines.count : 1;
    double height = lines * layout.height + 2.0 * kui_field_top(node, layout.height);
    text_strut_leave(app, strut);
    kui_scratch_release(app, mark);
    app->text_line_height = saved;
    app->text_letter_spacing = saved_spacing;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
    app->text_features = saved_features;
    return height;
}

void kui_text_node_caret(KuiAppRec *app, const KuiNodeRec *node, int index,
                         double *x, double *y, double *height) {
    double saved = app->text_line_height;
    int saved_weight = app->text_font_weight;
    int saved_italic = app->text_italic;
    int saved_features = app->text_features;
    double saved_spacing = app->text_letter_spacing;
    double saved_word_spacing = app->text_word_spacing;
    double saved_text_indent = app->text_indent;
    app->text_line_height = node->style.line_height;
    TextStrut strut = text_strut_enter(app, node);
    app->text_features = kui_text_features(&node->style);
    app->text_letter_spacing = node->style.letter_spacing;
    app->text_word_spacing = node->style.word_spacing;
    app->text_indent = node->style.text_indent;
    app->text_font_weight = node->style.font_weight;
    app->text_italic = node->style.italic;
    KuiScratchMark mark = kui_scratch_mark(app);
    NodeTextLayout layout;
    node_text_layout(app, node, &layout);
    int display = display_index(&layout, index);
    int line = 0;
    while (line + 1 < layout.lines.count && display >= layout.lines.starts[line + 1]) line++;
    *x = node_line_indent_x(app, node, &layout, line) + line_offset(app, &layout, line, display);
    *y = layout.y + line * layout.height;
    *height = layout.height;
    text_strut_leave(app, strut);
    kui_scratch_release(app, mark);
    app->text_line_height = saved;
    app->text_features = saved_features;
    app->text_letter_spacing = saved_spacing;
    app->text_word_spacing = saved_word_spacing;
    app->text_indent = saved_text_indent;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
}

int kui_text_node_index(KuiAppRec *app, const KuiNodeRec *node, double x, double y) {
    double saved = app->text_line_height;
    int saved_weight = app->text_font_weight;
    int saved_italic = app->text_italic;
    int saved_features = app->text_features;
    double saved_spacing = app->text_letter_spacing;
    double saved_word_spacing = app->text_word_spacing;
    double saved_text_indent = app->text_indent;
    app->text_line_height = node->style.line_height;
    TextStrut strut = text_strut_enter(app, node);
    app->text_features = kui_text_features(&node->style);
    app->text_letter_spacing = node->style.letter_spacing;
    app->text_word_spacing = node->style.word_spacing;
    app->text_indent = node->style.text_indent;
    app->text_font_weight = node->style.font_weight;
    app->text_italic = node->style.italic;
    KuiScratchMark mark = kui_scratch_mark(app);
    NodeTextLayout layout;
    node_text_layout(app, node, &layout);
    double row = floor((y - layout.y) / layout.height);
    int line = row <= 0.0 ? 0 : row >= layout.lines.count - 1 ? layout.lines.count - 1 : (int)row;
    TextGeometry geometry;
    shape_line(app, layout.text, layout.lines.starts[line], layout.lines.ends[line], layout.size,
               0, 0, 0, NULL, 0, &geometry);
    int index = geometry.count ? geometry_index(&geometry, x - node_line_indent_x(app, node, &layout, line)) : layout.lines.starts[line];
    int source = layout.source != NULL ? layout.source[index] : index;
    text_strut_leave(app, strut);
    kui_scratch_release(app, mark);
    app->text_line_height = saved;
    app->text_features = saved_features;
    app->text_letter_spacing = saved_spacing;
    app->text_word_spacing = saved_word_spacing;
    app->text_indent = saved_text_indent;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
    return source;
}

static float *range_rect_push(KuiAppRec *app) {
    if (app->range_rect_count == app->range_rect_capacity) {
        int capacity = app->range_rect_capacity > 0 ? app->range_rect_capacity * 2 : 16;
        void *grown = realloc(app->range_rects, (size_t)capacity * sizeof(*app->range_rects));
        if (grown == NULL) return NULL;
        app->range_rects = grown;
        app->range_rect_capacity = capacity;
    }
    return app->range_rects[app->range_rect_count++];
}

static int layout_ranges(KuiAppRec *app, const KuiNodeRec *node, const NodeTextLayout *layout,
                         int start, int end) {
    app->range_rect_count = 0;
    for (int i = 0; i < layout->lines.count && start < end; i++) {
        int from = start > layout->lines.starts[i] ? start : layout->lines.starts[i];
        int to = end < layout->lines.ends[i] ? end : layout->lines.ends[i];
        if (to <= from) continue;
        double top = layout->y + i * layout->height;
        if (app->text_windowed && (top + layout->height < app->text_window[1] || top > app->text_window[3])) continue;
        KuiScratchMark mark = kui_scratch_mark(app);
        TextGeometry geometry;
        shape_line(app, layout->text, layout->lines.starts[i], layout->lines.ends[i], layout->size,
                   0, 0, 0, NULL, 0, &geometry);
        float *rect = NULL;
        for (int c = 0; c < geometry.count; c++) {
            TextCluster *cluster = &geometry.clusters[c];
            if (cluster->end <= from || cluster->start >= to || cluster->right <= cluster->left) {
                rect = NULL;
                continue;
            }
            double left = node_line_indent_x(app, node, layout, i) + cluster->left;
            if (rect != NULL && fabs(rect[0] + rect[2] - left) < 0.01) {
                rect[2] = (float)(node_line_indent_x(app, node, layout, i) + cluster->right - rect[0]);
            } else if ((rect = range_rect_push(app)) != NULL) {
                rect[0] = (float)left;
                rect[1] = (float)(layout->y + i * layout->height);
                rect[2] = (float)(cluster->right - cluster->left);
                rect[3] = (float)layout->height;
            }
        }
        kui_scratch_release(app, mark);
    }
    return app->range_rect_count;
}

int kui_text_node_ranges(KuiAppRec *app, const KuiNodeRec *node, int start, int end) {
    if (start > end) { int swap = start; start = end; end = swap; }
    double saved = app->text_line_height;
    int saved_weight = app->text_font_weight;
    int saved_italic = app->text_italic;
    int saved_features = app->text_features;
    double saved_spacing = app->text_letter_spacing;
    double saved_word_spacing = app->text_word_spacing;
    double saved_text_indent = app->text_indent;
    app->text_line_height = node->style.line_height;
    TextStrut strut = text_strut_enter(app, node);
    app->text_features = kui_text_features(&node->style);
    app->text_letter_spacing = node->style.letter_spacing;
    app->text_word_spacing = node->style.word_spacing;
    app->text_indent = node->style.text_indent;
    app->text_font_weight = node->style.font_weight;
    app->text_italic = node->style.italic;
    KuiScratchMark mark = kui_scratch_mark(app);
    NodeTextLayout layout;
    node_text_layout(app, node, &layout);
    layout_ranges(app, node, &layout, display_index(&layout, start), display_index(&layout, end));
    text_strut_leave(app, strut);
    kui_scratch_release(app, mark);
    app->text_line_height = saved;
    app->text_features = saved_features;
    app->text_letter_spacing = saved_spacing;
    app->text_word_spacing = saved_word_spacing;
    app->text_indent = saved_text_indent;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
    return app->range_rect_count;
}

/* Compose once for painting, underline ranges, and the IME caret. */
static void preedit_layout(KuiAppRec *app, const KuiNodeRec *node, NodeTextLayout *layout,
                           int *start, int *end, int *caret) {
    node_text_layout(app, node, layout);
    int from = node->caret_index, to = from;
    if (node->selection_start != node->selection_end) {
        from = node->selection_start < node->selection_end ? node->selection_start : node->selection_end;
        to = node->selection_start > node->selection_end ? node->selection_start : node->selection_end;
    }
    from = display_index(layout, from);
    to = display_index(layout, to);
    char preedit[3 * KUI_EVENT_TEXT_CAP];
    int length = 0, cursor_index = 0;
    const char *cursor = node->preedit;
    while (*cursor && length < (int)sizeof(preedit) - 1) {
        const char *before = cursor;
        next_codepoint(&cursor);
        int bytes = node->secure ? 3 : (int)(cursor - before);
        if (length + bytes >= (int)sizeof(preedit)) break;
        if (node->secure) memcpy(preedit + length, "•", 3);
        else memcpy(preedit + length, before, (size_t)bytes);
        length += bytes;
        if (cursor - node->preedit <= node->preedit_caret) cursor_index = length;
    }
    char *composed = kui_scratch(app, (size_t)layout->length + (size_t)length + 1);
    if (composed != NULL) {
        memcpy(composed, layout->text, (size_t)from);
        memcpy(composed + from, preedit, (size_t)length);
        memcpy(composed + from + length, layout->text + to, (size_t)(layout->length - to + 1));
        layout->text = composed;
    } else length = cursor_index = to = from;
    layout->length += length - (to - from);
    *start = from;
    *end = from + length;
    *caret = from + cursor_index;
    layout_lines(app, node, layout);
    layout_follow_caret(node, layout, *caret);
}

void kui_text_field_view(KuiAppRec *app, const KuiNodeRec *node, KuiFieldView *view) {
    double saved = app->text_line_height;
    int saved_weight = app->text_font_weight;
    int saved_italic = app->text_italic;
    int saved_features = app->text_features;
    double saved_spacing = app->text_letter_spacing;
    double saved_word_spacing = app->text_word_spacing;
    double saved_text_indent = app->text_indent;
    app->text_line_height = node->style.line_height;
    TextStrut strut = text_strut_enter(app, node);
    app->text_features = kui_text_features(&node->style);
    app->text_letter_spacing = node->style.letter_spacing;
    app->text_word_spacing = node->style.word_spacing;
    app->text_indent = node->style.text_indent;
    app->text_font_weight = node->style.font_weight;
    app->text_italic = node->style.italic;
    KuiScratchMark mark = kui_scratch_mark(app);
    NodeTextLayout layout;
    int start, end, caret;
    if (node->preedit[0] != '\0') {
        preedit_layout(app, node, &layout, &start, &end, &caret);
    } else {
        node_text_layout(app, node, &layout);
        caret = display_index(&layout, node->caret_index);
    }
    memset(view, 0, sizeof(*view));
    view->caret_h = layout.height;
    if (layout.lines.count > 0) {
        view->view_w = layout.width;
        view->view_h = fmax(layout.height, node->h - 2.0 * kui_field_top(node, layout.height));
        if (node->multiline) {
            int line = 0;
            while (line + 1 < layout.lines.count && caret >= layout.lines.starts[line + 1]) line++;
            view->caret_y = line * layout.height;
            view->range_y = fmax(0.0, layout.lines.count * layout.height - view->view_h);
        } else if (layout.lines.widths[0] > layout.width) {
            /* The caret after the last character needs room of its own. */
            view->caret_x = app->text_indent + line_offset(app, &layout, 0, caret);
            view->range_x = layout.lines.widths[0] + app->text_indent + 1.5 - layout.width;
        }
    }
    text_strut_leave(app, strut);
    kui_scratch_release(app, mark);
    app->text_line_height = saved;
    app->text_features = saved_features;
    app->text_letter_spacing = saved_spacing;
    app->text_word_spacing = saved_word_spacing;
    app->text_indent = saved_text_indent;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
}

int kui_text_node_preedit_geometry(KuiAppRec *app, const KuiNodeRec *node,
                                   double *x, double *y, double *height) {
    double saved = app->text_line_height;
    int saved_weight = app->text_font_weight;
    int saved_italic = app->text_italic;
    int saved_features = app->text_features;
    double saved_spacing = app->text_letter_spacing;
    double saved_word_spacing = app->text_word_spacing;
    double saved_text_indent = app->text_indent;
    app->text_line_height = node->style.line_height;
    TextStrut strut = text_strut_enter(app, node);
    app->text_features = kui_text_features(&node->style);
    app->text_letter_spacing = node->style.letter_spacing;
    app->text_word_spacing = node->style.word_spacing;
    app->text_indent = node->style.text_indent;
    app->text_font_weight = node->style.font_weight;
    app->text_italic = node->style.italic;
    KuiScratchMark mark = kui_scratch_mark(app);
    NodeTextLayout layout;
    int start, end, caret;
    preedit_layout(app, node, &layout, &start, &end, &caret);
    int line = 0;
    while (line + 1 < layout.lines.count && caret >= layout.lines.starts[line + 1]) line++;
    TextGeometry geometry;
    shape_line(app, layout.text, layout.lines.starts[line], layout.lines.ends[line], layout.size, 0, 0, 0, NULL, 0, &geometry);
    double offset = geometry_caret(&geometry, caret);
    if (caret == end && start < end) {
        for (int i = 0; i < geometry.count; i++) {
            TextCluster *cluster = &geometry.clusters[i];
            if (cluster->end == caret) {
                offset = cluster->rtl ? cluster->left : cluster->right;
                break;
            }
        }
    }
    *x = node_line_indent_x(app, node, &layout, line) + offset;
    *y = layout.y + line * layout.height;
    *height = layout.height;
    layout_ranges(app, node, &layout, start, end);
    text_strut_leave(app, strut);
    kui_scratch_release(app, mark);
    app->text_line_height = saved;
    app->text_features = saved_features;
    app->text_letter_spacing = saved_spacing;
    app->text_word_spacing = saved_word_spacing;
    app->text_indent = saved_text_indent;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
    return app->range_rect_count;
}

static unsigned long long text_emit_hash(KuiAppRec *app, const KuiNodeRec *node, uint32_t color) {
    unsigned long long hash = 1469598103934665603ull;
    hash = kui_hash_bytes(hash, node->text, strlen(node->text));
    hash = kui_hash_bytes(hash, node->preedit, strlen(node->preedit));
    int values[] = {node->style.vertical_lr, (int)(node->style.font_size * 64.0), (int)(node->style.line_height * 100.0),
                    (int)(node->style.letter_spacing * 100.0), node->style.tabular_nums,
                    (int)(node->style.word_spacing * 100.0), (int)(node->style.text_indent * 100.0),
                    node->style.italic ? 1 : 0,
                    node->style.font_weight, node->style.font_family, app->default_family, node->style.white_space, kui_mirror_text_align(node),
                    node->style.text_overflow, node->style.line_limit, node->style.overflow_wrap, node->style.word_break,
                    (int)(node->style.padding[kui_mirror_side(node, 0)] * 100.0), (int)(node->style.padding[1] * 100.0),
                    (int)(node->style.padding[kui_mirror_side(node, 2)] * 100.0),
                    (int)(node->w * 16.0), (int)color, app->text_blur_q,
                    node->selection_start, node->selection_end, node->caret_index,
                    node->secure ? 1 : 0, (int)(app->render_scale * fmax(1.0, app->text_raster_boost) * 100.0),
                    (int)(node->style.strut_size * 100.0), (int)(node->style.strut_line_height * 100.0),
                    (int)(node->style.wrap.left * 100.0f), (int)(node->style.wrap.left_bottom * 100.0f),
                    (int)(node->style.wrap.right * 100.0f), (int)(node->style.wrap.right_bottom * 100.0f)};
    hash = kui_hash_bytes(hash, values, sizeof(values));
    for (int i = 0; i < node->span_count && i < KUI_TEXT_SPAN_CAP; i++) {
        const KuiTextSpan *span = &app->text_span_arena[node->span_first + i];
        /* The pointer and press states change a span's colors, so cached glyphs must follow them. */
        int span_state = (node->span_first + i + 1 == app->hover_text_span ? 1 : 0) |
                         (node->span_first + i + 1 == app->press_text_span ? 2 : 0);
        int span_values[] = {span->start, span->end, span->family, (int)(span->font_size * 64.0),
                             (int)span->color, (int)span->background, (int)span->border_color,
                             (int)(span->radius * 100.0), (int)(span->pad_x * 100.0),
                             (int)(span->pad_y * 100.0), (int)(span->border * 100.0),
                             span->weight, (int)span->flags, (int)(span->shift * 100.0), span->message,
                             (int)span->hover_color, (int)span->active_color,
                             (int)(span->margin_left * 100.0), (int)(span->margin_right * 100.0), span_state};
        hash = kui_hash_bytes(hash, span_values, sizeof(span_values));
    }
    return hash;
}

static bool text_emit_matches(const KuiTextEmitCache *entry, const KuiNodeRec *node,
                              uint32_t color, unsigned long long hash) {
    return entry->used && entry->hash == hash &&
           entry->line_height == (int)(node->style.line_height * 100.0) &&
           entry->font_weight == node->style.font_weight &&
           entry->white_space == node->style.white_space &&
           entry->text_align == kui_mirror_text_align(node) &&
           entry->width == node->w && entry->color == color &&
           strcmp(entry->key, node->key) == 0;
}

static unsigned text_emit_slot(unsigned long long hash, unsigned capacity) {
    return (unsigned)(hash ^ (hash >> 32)) & (capacity - 1u);
}

/* Room for one more entry. The table doubles before a store fills it past half. From
 * KUI_TEXT_EMIT_SLOTS on, it first drops the text that no recent frame drew, so an app that keeps
 * showing new strings neither grows nor searches a full table. Entries leave only when the table is
 * rebuilt or cleared, so linear probing needs no tombstones. */
static bool text_emit_reserve(KuiAppRec *app) {
    int old_capacity = app->text_emit_capacity;
    if (old_capacity > 0 && (app->text_emit_count + 1) * 2 <= old_capacity) return true;
    KuiTextEmitCache *old = app->text_emit_cache;
    bool drop = old_capacity >= KUI_TEXT_EMIT_SLOTS;
    int capacity = old_capacity > 0 ? old_capacity * 2 : 64;
    if (drop) {
        int recent = 0;
        for (int i = 0; i < old_capacity; i++)
            if (old[i].used && app->frame - old[i].frame <= KUI_TEXT_EMIT_FRAMES) recent++;
        /* A quarter full at most, so the next rebuild is as many new strings away. */
        for (capacity = KUI_TEXT_EMIT_SLOTS; capacity < recent * 4;) capacity *= 2;
    }
    KuiTextEmitCache *table = calloc((size_t)capacity, sizeof(*table));
    if (table == NULL) return old_capacity > 0 && app->text_emit_count < old_capacity;
    int moved = 0;
    for (int i = 0; i < old_capacity; i++) {
        if (!old[i].used || (drop && app->frame - old[i].frame > KUI_TEXT_EMIT_FRAMES)) {
            free(old[i].quads);
            continue;
        }
        unsigned slot = text_emit_slot(old[i].hash, (unsigned)capacity);
        while (table[slot].used) slot = (slot + 1u) & ((unsigned)capacity - 1u);
        table[slot] = old[i];
        moved++;
    }
    free(old);
    app->text_emit_cache = table;
    app->text_emit_capacity = capacity;
    app->text_emit_count = moved;
    return true;
}

/* Open addressing over the whole table: the ring it replaced wrapped every 256 entries, so an app
 * with more text than that re-shaped its whole screen each frame. */
static KuiTextEmitCache *text_emit_lookup(KuiAppRec *app, const KuiNodeRec *node, uint32_t color,
                                          unsigned long long hash) {
    unsigned capacity = (unsigned)app->text_emit_capacity;
    if (capacity == 0) return NULL;
    unsigned slot = text_emit_slot(hash, capacity);
    for (unsigned probe = 0; probe < capacity; probe++) {
        KuiTextEmitCache *entry = &app->text_emit_cache[(slot + probe) & (capacity - 1u)];
        if (!entry->used) return NULL;
        if (text_emit_matches(entry, node, color, hash)) {
            entry->frame = app->frame;
            return entry;
        }
    }
    return NULL;
}

static void text_emit_store(KuiAppRec *app, const KuiNodeRec *node, uint32_t color,
                            unsigned long long hash, const KuiQuad *quads, int count) {
    if (count < 0 || !text_emit_reserve(app)) return;
    unsigned capacity = (unsigned)app->text_emit_capacity;
    unsigned slot = text_emit_slot(hash, capacity);
    KuiTextEmitCache *entry = &app->text_emit_cache[slot];
    for (unsigned probe = 0; probe < capacity; probe++) {
        KuiTextEmitCache *candidate = &app->text_emit_cache[(slot + probe) & (capacity - 1u)];
        if (!candidate->used) { entry = candidate; break; }
        if (candidate->hash == hash && strcmp(candidate->key, node->key) == 0) { entry = candidate; break; }
        if (probe == capacity - 1u) entry = candidate;
    }
    if (!entry->used) app->text_emit_count++;
    free(entry->quads);
    entry->quads = NULL;
    entry->count = 0;
    entry->used = true;
    entry->frame = app->frame;
    SDL_strlcpy(entry->key, node->key, sizeof(entry->key));
    entry->hash = hash;
    entry->line_height = (int)(node->style.line_height * 100.0);
    entry->font_weight = node->style.font_weight;
    entry->white_space = node->style.white_space;
    entry->text_align = kui_mirror_text_align(node);
    entry->width = node->w;
    entry->color = color;
    entry->origin_x = node->x;
    entry->origin_y = node->y;
    if (count > 0) {
        entry->quads = malloc((size_t)count * sizeof(KuiQuad));
        if (entry->quads != NULL) {
            memcpy(entry->quads, quads, (size_t)count * sizeof(KuiQuad));
            entry->count = count;
        }
    }
}

/* Line numbers for a multiline input's gutter. Each logical line gets one number, drawn at its
 * first visual line and right-aligned three points in from the gutter's edge. */
static int emit_gutter_numbers(KuiAppRec *app, const KuiNodeRec *node, const NodeTextLayout *layout,
                               uint32_t color, KuiQuad *out, int capacity) {
    uint32_t number_color = (node->style.gutter_text & 0xFFFFFF00u) | (color & 0xFFu);
    int produced = 0;
    int number = 0;
    for (int line = 0; line < layout->lines.count && produced < capacity; line++) {
        int start = layout->lines.starts[line];
        if (start > 0 && layout->text[start - 1] != '\n') continue;
        number++;
        double line_y = layout->y + line * layout->height;
        if (app->text_windowed && (line_y + 2.0 * layout->height < app->text_window[1] ||
                                   line_y - layout->height > app->text_window[3])) continue;
        char digits[16];
        snprintf(digits, sizeof(digits), "%d", number);
        int length = (int)strlen(digits);
        double width = measure_range(app, digits, length, layout->size);
        double x = node->x + node->style.gutter_width - 3.0 - width;
        double y = layout->y + line * layout->height;
        produced += shape_line(app, digits, 0, length, layout->size, x, y, number_color,
                               out + produced, capacity - produced, NULL);
    }
    return produced;
}

/* The part of a device pixel at which the text's box stands, in steps of 1/256 on each axis. */
static unsigned text_place(const KuiNodeRec *node, double density) {
    double x = node->x * density, y = node->y * density;
    unsigned across = (unsigned)floor((x - floor(x)) * 256.0 + 0.5) & 255u;
    unsigned down = (unsigned)floor((y - floor(y)) * 256.0 + 0.5) & 255u;
    return across << 8 | down;
}

static bool node_in_tree(const KuiAppRec *app, const KuiNodeRec *node) {
    return node >= app->nodes && node < app->nodes + app->node_count;
}

/* The place whose glyphs the text takes. The rasterizer draws a glyph for its place within a pixel, so
 * text at rest takes the glyphs of `here` and stays as sharp as new text. Text on the move keeps the
 * ones it had and slides them, which is smooth and shapes nothing; the first frame in which it stands
 * still draws it for its place. */
static unsigned text_phase(KuiAppRec *app, const KuiNodeRec *node, unsigned here) {
    if (!node_in_tree(app, node)) return here;
    KuiNodeState *state = kui_node_state(app, (int)(node - app->nodes));
    bool shown = state->text_identity == state->layout_identity && state->text_frame + 1 >= app->frame;
    if (!shown || (state->text_frame != app->frame && state->text_x == node->x && state->text_y == node->y))
        state->text_phase = here;
    state->text_identity = state->layout_identity;
    state->text_frame = app->frame;
    state->text_x = node->x;
    state->text_y = node->y;
    if (state->text_phase != here) app->text_moving = true;
    return state->text_phase;
}

int kui_text_node_emit(KuiAppRec *app, const KuiNodeRec *node, uint32_t color,
                       KuiQuad *out, int capacity) {
    double saved = app->text_line_height;
    int saved_weight = app->text_font_weight;
    int saved_italic = app->text_italic;
    int saved_features = app->text_features;
    double saved_spacing = app->text_letter_spacing;
    double saved_word_spacing = app->text_word_spacing;
    double saved_text_indent = app->text_indent;
    app->text_line_height = node->style.line_height;
    TextStrut strut = text_strut_enter(app, node);
    app->text_features = kui_text_features(&node->style);
    app->text_letter_spacing = node->style.letter_spacing;
    app->text_word_spacing = node->style.word_spacing;
    app->text_indent = node->style.text_indent;
    app->text_font_weight = node->style.font_weight;
    app->text_italic = node->style.italic;
    unsigned long long cache_hash = text_emit_hash(app, node, color);
    /* A long text draws the lines near its window, in steps, so scrolling a little finds the same ones. */
    int first_line = 0, last_line = INT_MAX;
    if (app->text_windowed) {
        double height = (double)line_height(app, node->style.font_size);
        double top = node->y + node->style.padding[1];
        first_line = (int)fmax(0.0, floor((app->text_window[1] - top) / height / 8.0) * 8.0 - 8.0);
        last_line = (int)fmin(1e9, fmax(0.0, ceil((app->text_window[3] - top) / height / 8.0) * 8.0 + 8.0));
        int window[] = {first_line, last_line};
        cache_hash = kui_hash_block(cache_hash, window, sizeof(window));
    }
    bool culled = false;
    bool cacheable = !node->style.vertical_lr && node->kind == KUI_TEXT && node->preedit[0] == '\0';
    double density = app->render_scale * fmax(1.0, app->text_raster_boost);
    bool moving = false;
    KuiTextEmitCache *cached = NULL;
    if (cacheable && out != NULL) {
        unsigned long long plain_hash = cache_hash;
        unsigned here = text_place(node, density), phase = text_phase(app, node, here);
        moving = phase != here;
        cache_hash = kui_hash_block(plain_hash, &phase, sizeof(phase));
        cached = text_emit_lookup(app, node, color, cache_hash);
        if (cached == NULL && moving) {
            /* The text changed on its way. */
            moving = false;
            if (node_in_tree(app, node)) kui_node_state(app, (int)(node - app->nodes))->text_phase = here;
            cache_hash = kui_hash_block(plain_hash, &here, sizeof(here));
            cached = text_emit_lookup(app, node, color, cache_hash);
        }
    }
    if (cached != NULL) {
        int copied = cached->count < capacity ? cached->count : capacity;
        if (copied > 0) memcpy(out, cached->quads, (size_t)copied * sizeof(KuiQuad));
        double across = node->x - cached->origin_x, down = node->y - cached->origin_y;
        /* Glyphs at the same part of a pixel are whole pixels apart. */
        if (!moving) {
            across = round(across * density) / density;
            down = round(down * density) / density;
        }
        float dx = (float)across, dy = (float)down;
        if (dx != 0.0f || dy != 0.0f) {
            for (int i = 0; i < copied; i++) {
                out[i].x += dx;
                out[i].y += dy;
            }
        }
        text_strut_leave(app, strut);
        app->text_line_height = saved;
        app->text_features = saved_features;
        app->text_letter_spacing = saved_spacing;
    app->text_word_spacing = saved_word_spacing;
    app->text_indent = saved_text_indent;
        app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
        return copied;
    }
    KuiScratchMark mark = kui_scratch_mark(app);
    NodeTextLayout layout;
    int produced = 0;
    if (node->style.vertical_lr) {
        app->text_vertical = true;
        produced = shape_line(app, node->text, 0, (int)strlen(node->text), node->style.font_size,
                              node->x, node->y, color, out, capacity, NULL);
        app->text_vertical = false;
        goto done;
    }
    if (node->kind == KUI_INPUT && node->preedit[0] != '\0') {
        int start, end, caret;
        preedit_layout(app, node, &layout, &start, &end, &caret);
    } else node_text_layout(app, node, &layout);
    bool ellipsis = node->style.text_overflow == KUI_TEXT_OVERFLOW_ELLIPSIS &&
                    (node->style.white_space == KUI_WHITE_SPACE_NOWRAP ||
                     node->style.white_space == KUI_WHITE_SPACE_PRE) &&
                    layout.lines.count == 1 && layout.lines.starts[0] == 0 &&
                    !kui_text_is_rtl(layout.text);
    /* A field scrolls inside its own box, so its lines are chosen by where they are. */
    if (node->kind == KUI_INPUT && app->text_windowed) {
        first_line = (int)fmax(0.0, floor((app->text_window[1] - layout.y) / layout.height) - 2.0);
        last_line = (int)fmin(1e9, fmax(0.0, ceil((app->text_window[3] - layout.y) / layout.height) + 2.0));
    }
    app->text_drawing = true;
    for (int line = first_line; line < layout.lines.count && line < last_line && produced < capacity; line++) {
        int start = layout.lines.starts[line];
        int end = layout.lines.ends[line];
        double line_x = node_line_indent_x(app, node, &layout, line);
        double line_y = layout.y + line * layout.height;
        /* A line far wider than the window draws the glyphs near it. */
        app->text_cull = app->text_windowed && end - start > KUI_LONG_TEXT;
        culled |= app->text_cull;
        if (layout.shortened && line == layout.lines.count - 1 && !kui_text_is_rtl(layout.text)) {
            double kept = 0.0;
            int cut = shortened_end(app, layout.text, start, end, layout.size, layout.width, &kept);
            /* A centred line stands by the width that it has now. */
            layout.lines.widths[line] = kept + measure_ellipsis(app, layout.size);
            line_x = node_line_indent_x(app, node, &layout, line);
            if (cut > start)
                produced += emit_line(app, layout.text, start, cut, layout.size, line_x, line_y, color, out + produced,
                                      capacity - produced);
            int spans = app->text_span_count;
            app->text_span_count = 0;
            produced += shape_line(app, KUI_ELLIPSIS_UTF8, 0, 3, layout.size, line_x + kept, line_y, color, out + produced,
                                   capacity - produced, NULL);
            app->text_span_count = spans;
            continue;
        }
        if (ellipsis) {
            double available = layout.width - (line == 0 ? app->text_indent : 0.0);
            double prefix_width = 0.0;
            int cut = ellipsis_prefix(app, layout.text, end, layout.size, available, &prefix_width);
            if (cut >= 0) {
                if (cut > start) {
                    produced += emit_line(app, layout.text, start, cut, layout.size,
                                          line_x, line_y, color, out + produced,
                                          capacity - produced);
                }
                int spans = app->text_span_count;
                app->text_span_count = 0;
                produced += shape_line(app, KUI_ELLIPSIS_UTF8, 0, 3, layout.size,
                                       line_x + prefix_width, line_y, color,
                                       out + produced, capacity - produced, NULL);
                app->text_span_count = spans;
                continue;
            }
        }
        produced += emit_line(app, layout.text, start, end, layout.size,
                              line_x, line_y, color, out + produced, capacity - produced);
    }
    app->text_cull = app->text_drawing = false;
    app->text_plain.text = NULL;
    if (node->kind == KUI_INPUT && node->multiline && node->style.gutter_width > 0.0 && produced < capacity)
        produced += emit_gutter_numbers(app, node, &layout, color, out + produced, capacity - produced);
done:
    text_strut_leave(app, strut);
    kui_scratch_release(app, mark);
    app->text_line_height = saved;
    app->text_features = saved_features;
    app->text_letter_spacing = saved_spacing;
    app->text_word_spacing = saved_word_spacing;
    app->text_indent = saved_text_indent;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
    /* A full buffer may have cut a long text short; its caller asks again with more room. */
    if (cacheable && out != NULL && !culled && (!app->text_windowed || produced < capacity))
        text_emit_store(app, node, color, cache_hash, out, produced);
    return produced;
}
