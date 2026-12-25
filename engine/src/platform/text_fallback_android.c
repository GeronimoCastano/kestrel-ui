#include <android/font.h>
#include <android/font_matcher.h>
#include <SDL3/SDL.h>
#include "../internal.h"

bool kui_platform_fallback_face(uint32_t codepoint, bool bold, char *path, size_t path_capacity,
                                int *face_index, char *postscript, size_t postscript_capacity) {
    uint16_t text[3];
    uint32_t length = 0;
    if (codepoint >= 0x10000) {
        text[length++] = (uint16_t)(0xD800 + ((codepoint - 0x10000) >> 10));
        text[length++] = (uint16_t)(0xDC00 + ((codepoint - 0x10000) & 0x3FF));
    } else text[length++] = (uint16_t)codepoint;
    /* The selector asks for colours where a letter font also has the symbol. */
    if (kui_emoji_codepoint(codepoint)) text[length++] = 0xFE0F;

    AFontMatcher *matcher = AFontMatcher_create();
    if (matcher == NULL) return false;
    /* Chinese, Japanese and Korean share codepoints and draw them in their own way. */
    char locales[256] = "";
    int count = 0;
    SDL_Locale **wanted = SDL_GetPreferredLocales(&count);
    for (int i = 0; i < count; i++) {
        SDL_strlcat(locales, i > 0 ? "," : "", sizeof(locales));
        SDL_strlcat(locales, wanted[i]->language, sizeof(locales));
        if (wanted[i]->country != NULL) {
            SDL_strlcat(locales, "-", sizeof(locales));
            SDL_strlcat(locales, wanted[i]->country, sizeof(locales));
        }
    }
    SDL_free(wanted);
    if (locales[0] != '\0') AFontMatcher_setLocales(matcher, locales);
    AFontMatcher_setStyle(matcher, bold ? AFONT_WEIGHT_BOLD : AFONT_WEIGHT_NORMAL, false);
    uint32_t run = 0;
    AFont *font = AFontMatcher_match(matcher, "sans-serif", text, length, &run);
    AFontMatcher_destroy(matcher);
    if (font == NULL) return false;
    const char *file = AFont_getFontFilePath(font);
    int index = (int)AFont_getCollectionIndex(font);
    bool fits = file != NULL && SDL_strlen(file) < path_capacity;
    if (fits) {
        SDL_strlcpy(path, file, path_capacity);
        *face_index = index;
        const char *name = SDL_strrchr(file, '/');
        SDL_snprintf(postscript, postscript_capacity, "%s#%d", name != NULL ? name + 1 : file, index);
    }
    AFont_close(font);
    /* The caller checks that the font has the codepoint: with none, the matcher answers with the first font. */
    return fits;
}
