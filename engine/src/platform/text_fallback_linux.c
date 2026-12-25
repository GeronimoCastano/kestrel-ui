#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include "../internal.h"

/* fontconfig knows the fonts of every Linux desktop. Its library is loaded when a text needs it, so an app also
 * starts where it is missing. The types and numbers below are part of its stable interface. */
typedef struct FcPattern FcPattern;
typedef struct FcCharSet FcCharSet;
enum { MATCH_PATTERN = 0, FOUND = 0, WEIGHT_BOLD = 200 };

static struct {
    bool tried, ready;
    FcPattern *(*pattern_create)(void);
    void (*pattern_destroy)(FcPattern *);
    int (*add_charset)(FcPattern *, const char *, const FcCharSet *);
    int (*add_string)(FcPattern *, const char *, const unsigned char *);
    int (*add_bool)(FcPattern *, const char *, int);
    int (*add_integer)(FcPattern *, const char *, int);
    FcCharSet *(*charset_create)(void);
    void (*charset_destroy)(FcCharSet *);
    int (*charset_add)(FcCharSet *, uint32_t);
    int (*charset_has)(const FcCharSet *, uint32_t);
    int (*substitute)(void *, FcPattern *, int);
    void (*defaults)(FcPattern *);
    FcPattern *(*match)(void *, FcPattern *, int *);
    int (*get_string)(const FcPattern *, const char *, int, unsigned char **);
    int (*get_integer)(const FcPattern *, const char *, int, int *);
    int (*get_charset)(const FcPattern *, const char *, int, FcCharSet **);
} fc;

static bool open_fontconfig(void) {
    if (fc.tried) return fc.ready;
    fc.tried = true;
    void *library = dlopen("libfontconfig.so.1", RTLD_NOW | RTLD_LOCAL);
    if (library == NULL) return false;
    struct { void **at; const char *name; } wanted[] = {
        {(void **)&fc.pattern_create, "FcPatternCreate"}, {(void **)&fc.pattern_destroy, "FcPatternDestroy"},
        {(void **)&fc.add_charset, "FcPatternAddCharSet"}, {(void **)&fc.add_string, "FcPatternAddString"},
        {(void **)&fc.add_bool, "FcPatternAddBool"}, {(void **)&fc.add_integer, "FcPatternAddInteger"},
        {(void **)&fc.charset_create, "FcCharSetCreate"},
        {(void **)&fc.charset_destroy, "FcCharSetDestroy"}, {(void **)&fc.charset_add, "FcCharSetAddChar"},
        {(void **)&fc.charset_has, "FcCharSetHasChar"}, {(void **)&fc.substitute, "FcConfigSubstitute"},
        {(void **)&fc.defaults, "FcDefaultSubstitute"}, {(void **)&fc.match, "FcFontMatch"},
        {(void **)&fc.get_string, "FcPatternGetString"}, {(void **)&fc.get_integer, "FcPatternGetInteger"},
        {(void **)&fc.get_charset, "FcPatternGetCharSet"},
    };
    fc.ready = true;
    for (size_t i = 0; i < sizeof(wanted) / sizeof(wanted[0]); i++) {
        *wanted[i].at = dlsym(library, wanted[i].name);
        if (*wanted[i].at == NULL) fc.ready = false;
    }
    return fc.ready;
}

/* The best font of a family for the codepoint, in the person's language. */
static bool find(uint32_t codepoint, const char *family, bool color, bool bold, char *path, size_t path_capacity,
                 int *face_index, char *postscript, size_t postscript_capacity) {
    FcPattern *pattern = fc.pattern_create();
    FcCharSet *set = fc.charset_create();
    bool found = false;
    if (pattern != NULL && set != NULL) {
        fc.charset_add(set, codepoint);
        fc.add_charset(pattern, "charset", set);
        fc.add_string(pattern, "family", (const unsigned char *)family);
        if (color) fc.add_bool(pattern, "color", 1);
        if (bold) fc.add_integer(pattern, "weight", WEIGHT_BOLD);
        fc.substitute(NULL, pattern, MATCH_PATTERN);
        fc.defaults(pattern);
        int result = 0;
        FcPattern *font = fc.match(NULL, pattern, &result);
        unsigned char *file = NULL;
        FcCharSet *covers = NULL;
        int index = 0;
        if (font != NULL && fc.get_string(font, "file", 0, &file) == FOUND && file != NULL &&
            fc.get_charset(font, "charset", 0, &covers) == FOUND && fc.charset_has(covers, codepoint) &&
            strlen((const char *)file) < path_capacity) {
            fc.get_integer(font, "index", 0, &index);
            snprintf(path, path_capacity, "%s", (const char *)file);
            /* The upper half names an instance of a variable font. The engine sets the weight itself. */
            *face_index = index & 0xFFFF;
            const char *name = strrchr(path, '/');
            snprintf(postscript, postscript_capacity, "%s#%d", name != NULL ? name + 1 : path, *face_index);
            found = true;
        }
        if (font != NULL) fc.pattern_destroy(font);
    }
    if (set != NULL) fc.charset_destroy(set);
    if (pattern != NULL) fc.pattern_destroy(pattern);
    return found;
}

bool kui_platform_fallback_face(uint32_t codepoint, bool bold, char *path, size_t path_capacity,
                                int *face_index, char *postscript, size_t postscript_capacity) {
    if (!open_fontconfig()) return false;
    if (kui_emoji_codepoint(codepoint) &&
        find(codepoint, "emoji", true, false, path, path_capacity, face_index, postscript, postscript_capacity)) return true;
    return find(codepoint, "sans-serif", false, bold, path, path_capacity, face_index, postscript, postscript_capacity);
}
