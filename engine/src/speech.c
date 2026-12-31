/* Reading text aloud, the part that every platform shares. kui/speech.kes is the API that apps use. A headless run
 * keeps what it would say, for tests, and makes no sound. */
#include "internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct Said {
    struct Said *next;
    KuiApp app;
    char *field[3];
} Said;
static Said *g_said;

static bool fail(KuiAppRec *app, const char *why) {
    if (app != NULL && app->native_error[0] == '\0') kui_system_error(app, why);
    return false;
}

static char low(char c) { return c == '_' ? '-' : (char)SDL_tolower((unsigned char)c); }

int kui_speech_match(const char *wanted, const char *voice) {
    size_t i = 0;
    while (wanted[i] != '\0' && low(wanted[i]) == low(voice[i])) i++;
    if (wanted[i] == '\0' && voice[i] == '\0') return 2;
    /* The part before the first "-" is the language. */
    size_t language = strcspn(wanted, "-_"), other = strcspn(voice, "-_");
    return language > 0 && language == other && i >= language ? 1 : 0;
}

bool kui_speech_say(KuiApp handle, const char *text, const char *language, double rate) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return false;
    app->native_error[0] = '\0';
    if (text == NULL || text[0] == '\0') return fail(app, "there is no text to say");
    if (!(rate > 0 && rate <= 10)) return fail(app, "the rate is above 0 and at most 10");
    if (language == NULL) language = "";
    if (!app->headless) return kui_system_say(app, text, language, rate) || fail(app, "this system could not read the text aloud");
    char speed[32];
    SDL_snprintf(speed, sizeof(speed), "%.4g", rate);
    Said *said = SDL_calloc(1, sizeof(*said)), **end = &g_said;
    if (said == NULL) return false;
    *said = (Said){.app = handle, .field = {SDL_strdup(text), SDL_strdup(language), SDL_strdup(speed)}};
    while (*end != NULL) end = &(*end)->next;
    *end = said;
    return true;
}

void kui_speech_stop(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app != NULL && !app->headless) kui_system_hush(app);
}

bool kui_speech_voice(KuiApp handle, const char *language) {
    static char asked[64];
    static Uint64 until;
    static bool found;
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return false;
    if (app->headless) return true;
    if (language == NULL) language = "";
    /* A view asks in every frame, and the systems read their list of voices slowly. */
    Uint64 now = SDL_GetTicks();
    if (now < until && strcmp(asked, language) == 0) return found;
    found = kui_system_voice(app, language);
    until = strlen(language) < sizeof(asked) ? now + (found ? 10000 : 1000) : 0;
    SDL_strlcpy(asked, language, sizeof(asked));
    return found;
}

static const char *said_field(KuiApp app, int index, int field) {
    if (index < 0 || field < 0 || field > 2) return NULL;
    for (Said *said = g_said; said != NULL; said = said->next)
        if (said->app == app && index-- == 0) return said->field[field];
    return NULL;
}

int kui_said_length(KuiApp app, int index, int field) {
    const char *text = said_field(app, index, field);
    return text != NULL ? (int)strlen(text) : -1;
}

int kui_said_byte(KuiApp app, int index, int field, int byte) {
    return byte >= 0 && byte < kui_said_length(app, index, field) ? (unsigned char)said_field(app, index, field)[byte] : 0;
}
