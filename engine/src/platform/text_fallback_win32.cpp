/* DirectWrite's own fallback answers which font has a character, as it does for every Windows app. The Windows
 * SDK gives DirectWrite to C++ only. */
#include <windows.h>
#include <dwrite_3.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern "C" bool kui_emoji_codepoint(uint32_t codepoint);
extern "C" bool kui_platform_fallback_face(uint32_t codepoint, bool bold, char *path, size_t path_capacity, int *face_index,
                                           char *postscript, size_t postscript_capacity);

namespace {

template <typename T> struct Held {
    T *at = nullptr;
    Held() = default;
    Held(const Held &) = delete;
    Held &operator=(const Held &) = delete;
    ~Held() { if (at != nullptr) at->Release(); }
    T *operator->() const { return at; }
};

/* The text that DirectWrite asks about. It lives on the stack of the one call that uses it. */
class Text final : public IDWriteTextAnalysisSource {
public:
    Text(const wchar_t *text, UINT32 length, const wchar_t *locale) : text_(text), length_(length), locale_(locale) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (!IsEqualGUID(id, __uuidof(IUnknown)) && !IsEqualGUID(id, __uuidof(IDWriteTextAnalysisSource))) {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        *out = this;
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE GetTextAtPosition(UINT32 at, const WCHAR **text, UINT32 *length) override {
        *text = at < length_ ? text_ + at : nullptr;
        *length = at < length_ ? length_ - at : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTextBeforePosition(UINT32 at, const WCHAR **text, UINT32 *length) override {
        *text = at > 0 && at <= length_ ? text_ : nullptr;
        *length = at > 0 && at <= length_ ? at : 0;
        return S_OK;
    }
    DWRITE_READING_DIRECTION STDMETHODCALLTYPE GetParagraphReadingDirection() override {
        return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
    }
    HRESULT STDMETHODCALLTYPE GetLocaleName(UINT32 at, UINT32 *length, const WCHAR **name) override {
        *length = at < length_ ? length_ - at : 0;
        *name = locale_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetNumberSubstitution(UINT32 at, UINT32 *length, IDWriteNumberSubstitution **out) override {
        *length = at < length_ ? length_ - at : 0;
        *out = nullptr;
        return S_OK;
    }

private:
    const wchar_t *text_;
    UINT32 length_;
    const wchar_t *locale_;
};

/* The file of a face, when it is one on this computer. */
bool file_of(IDWriteFontFace *face, char *path, size_t capacity) {
    UINT32 count = 1;
    Held<IDWriteFontFile> file;
    if (FAILED(face->GetFiles(&count, &file.at)) || file.at == nullptr) return false;
    const void *key = nullptr;
    UINT32 key_size = 0, length = 0;
    Held<IDWriteFontFileLoader> loader;
    Held<IDWriteLocalFontFileLoader> local;
    if (FAILED(file->GetReferenceKey(&key, &key_size)) || FAILED(file->GetLoader(&loader.at)) ||
        FAILED(loader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader), reinterpret_cast<void **>(&local.at))) ||
        FAILED(local->GetFilePathLengthFromKey(key, key_size, &length)) || length >= 1024) return false;
    wchar_t wide[1024];
    if (FAILED(local->GetFilePathFromKey(key, key_size, wide, 1024))) return false;
    /* FreeType opens a file by the name in the system's code page. Fonts of Windows have plain names; one that
     * does not fit is left out. */
    BOOL lost = FALSE;
    return WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, wide, -1, path, static_cast<int>(capacity), nullptr, &lost) > 0 && !lost;
}

} // namespace

bool kui_platform_fallback_face(uint32_t codepoint, bool bold, char *path, size_t path_capacity, int *face_index,
                                char *postscript, size_t postscript_capacity) {
    static IDWriteFactory2 *factory = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory2),
                                       reinterpret_cast<IUnknown **>(&factory)))) factory = nullptr;
    }
    if (factory == nullptr) return false;

    wchar_t text[4];
    UINT32 length = 0;
    if (codepoint >= 0x10000) {
        text[length++] = static_cast<wchar_t>(0xD800 + ((codepoint - 0x10000) >> 10));
        text[length++] = static_cast<wchar_t>(0xDC00 + ((codepoint - 0x10000) & 0x3FF));
    } else text[length++] = static_cast<wchar_t>(codepoint);
    const bool emoji = kui_emoji_codepoint(codepoint);
    if (emoji) text[length++] = 0xFE0F;
    text[length] = 0;
    wchar_t locale[LOCALE_NAME_MAX_LENGTH] = L"";
    GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH);

    Text source(text, length, locale);
    Held<IDWriteFontFallback> fallback;
    Held<IDWriteFont> font;
    Held<IDWriteFontFace> face;
    UINT32 mapped = 0;
    FLOAT scale = 1.0f;
    if (FAILED(factory->GetSystemFontFallback(&fallback.at)) ||
        FAILED(fallback->MapCharacters(&source, 0, length, nullptr, emoji ? L"Segoe UI Emoji" : L"Segoe UI",
                                       bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                       DWRITE_FONT_STRETCH_NORMAL,
                                       &mapped, &font.at, &scale)) ||
        font.at == nullptr || FAILED(font->CreateFontFace(&face.at)) || !file_of(face.at, path, path_capacity)) return false;
    *face_index = static_cast<int>(face->GetIndex());
    const char *name = strrchr(path, '\\');
    snprintf(postscript, postscript_capacity, "%s#%d", name != nullptr ? name + 1 : path, *face_index);
    return true;
}
