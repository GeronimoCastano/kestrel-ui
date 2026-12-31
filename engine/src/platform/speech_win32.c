/* Reading text aloud on Windows, through its speech interface SAPI. */
#include "../internal.h"
#define COBJMACROS
#include <windows.h>
#include <sapi.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

static const GUID VOICE = {0x96749377, 0x3391, 0x11D2, {0x9E, 0xE3, 0x00, 0xC0, 0x4F, 0x79, 0x73, 0x96}};
static const GUID ID_VOICE = {0x6C44DF74, 0x72B9, 0x4992, {0xA1, 0xEC, 0xEF, 0x99, 0x6E, 0x04, 0x22, 0xD4}};
static const GUID CATEGORY = {0xA910187F, 0x0C7A, 0x45AC, {0x92, 0xCC, 0x59, 0xED, 0xAF, 0xB7, 0x7B, 0x53}};
static const GUID ID_CATEGORY = {0x2D3D3845, 0x39AF, 0x4850, {0xBB, 0xF9, 0x40, 0xB4, 0x97, 0x80, 0x01, 0x1D}};
static ISpVoice *g_voice;

/* The voices of the settings app come first, then the older ones that programs install. */
static const wchar_t *const PLACES[] = {L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech_OneCore\\Voices",
                                        L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices"};

/* The voices name their language by its number in hexadecimal, such as 419 or 409;9. */
static int fits(ISpObjectToken *token, const char *language) {
    ISpDataKey *facts = NULL;
    WCHAR *number = NULL;
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    char tag[LOCALE_NAME_MAX_LENGTH] = "";
    if (FAILED(ISpObjectToken_OpenKey(token, L"Attributes", &facts)) || facts == NULL) return 0;
    if (SUCCEEDED(ISpDataKey_GetStringValue(facts, L"Language", &number)) && number != NULL) {
        LCID id = (LCID)wcstoul(number, NULL, 16);
        if (LCIDToLocaleName(id, name, LOCALE_NAME_MAX_LENGTH, 0) > 0)
            WideCharToMultiByte(CP_UTF8, 0, name, -1, tag, sizeof(tag), NULL, NULL);
        CoTaskMemFree(number);
    }
    ISpDataKey_Release(facts);
    return kui_speech_match(language, tag);
}

static ISpObjectToken *token_for(const char *language) {
    ISpObjectToken *best = NULL;
    int match = 0;
    for (int i = 0; i < 2 && match < 2; i++) {
        ISpObjectTokenCategory *category = NULL;
        IEnumSpObjectTokens *all = NULL;
        ISpObjectToken *each = NULL;
        if (FAILED(CoCreateInstance(&CATEGORY, NULL, CLSCTX_ALL, &ID_CATEGORY, (void **)&category))) return NULL;
        if (SUCCEEDED(ISpObjectTokenCategory_SetId(category, PLACES[i], FALSE)) &&
            SUCCEEDED(ISpObjectTokenCategory_EnumTokens(category, NULL, NULL, &all)) && all != NULL) {
            while (IEnumSpObjectTokens_Next(all, 1, &each, NULL) == S_OK && each != NULL) {
                int now = fits(each, language);
                if (now > match) {
                    if (best != NULL) ISpObjectToken_Release(best);
                    best = each;
                    match = now;
                } else ISpObjectToken_Release(each);
                each = NULL;
            }
            IEnumSpObjectTokens_Release(all);
        }
        ISpObjectTokenCategory_Release(category);
    }
    return best;
}

static bool speaker(void) {
    if (g_voice != NULL) return true;
    HRESULT ready = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(ready) && ready != RPC_E_CHANGED_MODE) return false;
    return SUCCEEDED(CoCreateInstance(&VOICE, NULL, CLSCTX_ALL, &ID_VOICE, (void **)&g_voice)) && g_voice != NULL;
}

bool kui_system_say(KuiAppRec *app, const char *text, const char *language, double rate) {
    if (!speaker()) return false;
    ISpObjectToken *token = language[0] != '\0' ? token_for(language) : NULL;
    if (language[0] != '\0' && token == NULL) {
        kui_system_error(app, "this computer has no voice for the language");
        return false;
    }
    int size = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    wchar_t *words = SDL_malloc((size_t)size * sizeof(*words));
    bool said = false;
    if (words != NULL && size > 0) {
        MultiByteToWideChar(CP_UTF8, 0, text, -1, words, size);
        ISpVoice_Speak(g_voice, NULL, SPF_PURGEBEFORESPEAK, NULL);
        ISpVoice_SetVoice(g_voice, token);
        /* From -10 for a third of the speed to 10 for three times. */
        ISpVoice_SetRate(g_voice, (long)SDL_clamp(lround(10.0 * log(rate) / log(3.0)), -10, 10));
        said = SUCCEEDED(ISpVoice_Speak(g_voice, words, SPF_ASYNC | SPF_IS_NOT_XML, NULL));
    }
    SDL_free(words);
    if (token != NULL) ISpObjectToken_Release(token);
    return said;
}

void kui_system_hush(KuiAppRec *app) {
    (void)app;
    if (g_voice != NULL) ISpVoice_Speak(g_voice, NULL, SPF_PURGEBEFORESPEAK, NULL);
}

bool kui_system_voice(KuiAppRec *app, const char *language) {
    (void)app;
    if (!speaker()) return false;
    if (language[0] == '\0') return true;
    ISpObjectToken *token = token_for(language);
    if (token == NULL) return false;
    ISpObjectToken_Release(token);
    return true;
}
