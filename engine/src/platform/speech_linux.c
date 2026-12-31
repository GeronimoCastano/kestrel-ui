/* Reading text aloud on Linux and the BSDs, through Speech Dispatcher, which GNOME and KDE use for their screen readers.
 * Its library is opened at run time, so no app gains a dependency. */
#include "../internal.h"

#include <dlfcn.h>

typedef struct Speaker Speaker;
typedef struct { char *name, *language, *variant; } Voice;

static Speaker *g_speaker;
static struct {
    Speaker *(*open)(const char *client, const char *connection, const char *user, int mode);
    int (*set_rate)(Speaker *speaker, int rate);
    int (*set_language)(Speaker *speaker, const char *language);
    int (*set_voice)(Speaker *speaker, const char *name);
    int (*say)(Speaker *speaker, int priority, const char *text);
    int (*cancel)(Speaker *speaker);
    Voice **(*voices)(Speaker *speaker);
} g_spd;

static bool speaker(KuiAppRec *app) {
    static bool tried;
    if (!tried) {
        tried = true;
        void *library = dlopen("libspeechd.so.2", RTLD_LAZY | RTLD_LOCAL);
        if (library != NULL) {
            *(void **)&g_spd.open = dlsym(library, "spd_open");
            *(void **)&g_spd.set_rate = dlsym(library, "spd_set_voice_rate");
            *(void **)&g_spd.set_language = dlsym(library, "spd_set_language");
            *(void **)&g_spd.set_voice = dlsym(library, "spd_set_synthesis_voice");
            *(void **)&g_spd.say = dlsym(library, "spd_say");
            *(void **)&g_spd.cancel = dlsym(library, "spd_cancel");
            *(void **)&g_spd.voices = dlsym(library, "spd_list_synthesis_voices");
            if (g_spd.open != NULL && g_spd.set_rate != NULL && g_spd.set_language != NULL && g_spd.set_voice != NULL &&
                g_spd.say != NULL && g_spd.cancel != NULL && g_spd.voices != NULL)
                g_speaker = g_spd.open("kestrel", "main", NULL, 0);
        }
    }
    if (g_speaker == NULL) kui_system_error(app, "this desktop reads nothing aloud without Speech Dispatcher");
    return g_speaker != NULL;
}

/* The list stays, because older versions of the library have no call that frees it. */
static const Voice *voice_for(const char *language) {
    static Voice **all;
    const Voice *best = NULL;
    int match = 0;
    if (all == NULL) all = g_spd.voices(g_speaker);
    for (int i = 0; all != NULL && all[i] != NULL; i++) {
        int fits = all[i]->language != NULL ? kui_speech_match(language, all[i]->language) : 0;
        if (fits <= match) continue;
        best = all[i];
        match = fits;
    }
    return best;
}

bool kui_system_say(KuiAppRec *app, const char *text, const char *language, double rate) {
    if (!speaker(app)) return false;
    if (language[0] != '\0') {
        const Voice *voice = voice_for(language);
        if (voice == NULL) {
            kui_system_error(app, "this computer has no voice for the language");
            return false;
        }
        g_spd.set_language(g_speaker, voice->language);
        g_spd.set_voice(g_speaker, voice->name);
    }
    g_spd.cancel(g_speaker);
    g_spd.set_rate(g_speaker, (int)SDL_clamp((rate - 1.0) * 100.0, -100.0, 100.0));
    return g_spd.say(g_speaker, 3 /* text */, text) >= 0;
}

void kui_system_hush(KuiAppRec *app) {
    (void)app;
    if (g_speaker != NULL) g_spd.cancel(g_speaker);
}

bool kui_system_voice(KuiAppRec *app, const char *language) {
    return speaker(app) && (language[0] == '\0' || voice_for(language) != NULL);
}
