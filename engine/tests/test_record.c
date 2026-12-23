/* Records through SDL's dummy driver, which hands over silence at the speed of a real microphone, and
 * reads the file back. No sound device is opened and nobody is asked for permission. */
#include <SDL3/SDL.h>
#include <kui/kui.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;

static void check(bool ok, const char *what) {
    if (ok) return;
    fprintf(stderr, "FAIL: %s\n", what);
    failures++;
}

static double seconds_in(const char *path, int rate) {
    SDL_AudioSpec spec;
    Uint8 *data = NULL;
    Uint32 length = 0;
    if (!SDL_LoadWAV(path, &spec, &data, &length)) return -1.0;
    SDL_free(data);
    if (spec.freq != rate || spec.channels != 1 || spec.format != SDL_AUDIO_S16) return -2.0;
    return length / 2.0 / rate;
}

int main(void) {
    SDL_setenv_unsafe("KUI_HEADLESS", "1", 1);
    SDL_setenv_unsafe("SDL_AUDIO_DRIVER", "dummy", 1);
    KuiApp app = kui_app_create("record", 100, 100, KUI_APP_HEADLESS);
    check(app != 0, "an app");
    const char *folder = SDL_GetPrefPath("kestrel", "record-test");
    char path[1024];
    SDL_snprintf(path, sizeof(path), "%sgrabaci\xc3\xb3n.wav", folder != NULL ? folder : "");

    check(kui_record_state() == KUI_RECORD_IDLE && !kui_record_finish(), "nothing runs at first");
    check(kui_record_start(app, path, 16000) == KUI_RECORD_RUNNING, "it starts");
    check(kui_record_start(app, "other.wav", 16000) == KUI_RECORD_RUNNING, "a second start joins the first");
    SDL_Delay(400);
    double shown = kui_record_seconds();
    check(shown > 0.1 && shown < 2.0, "the length follows the device");
    check(kui_record_finish(), "it finishes");
    check(kui_record_state() == KUI_RECORD_IDLE, "and is idle again");
    double saved = seconds_in(path, 16000);
    check(saved >= shown && saved < shown + 1.0, "the file holds what was shown");

    check(kui_record_start(app, path, 48000) == KUI_RECORD_RUNNING, "it starts again");
    kui_record_cancel();
    check(!SDL_GetPathInfo(path, NULL), "cancel deletes the file");

    check(kui_record_start(app, "/no/such/folder/x.wav", 48000) == KUI_RECORD_FAILED, "a bad path fails");
    check(kui_record_error_length() > 0 && kui_record_error_byte(0) == 'T', "and says why");
    check(kui_record_start(app, path, 10) == KUI_RECORD_FAILED, "a rate no device has fails");

    check(kui_record_start(app, path, 16000) == KUI_RECORD_RUNNING, "it starts once more");
    kui_app_destroy(app);
    check(!SDL_GetPathInfo(path, NULL), "an app that closes leaves no half recording");
    if (failures == 0) printf("record ok\n");
    return failures != 0;
}
