#include "internal.h"
#include "kui/kui.h"

#if !defined(SDL_PLATFORM_APPLE)
/* Windows and Android say no more than that someone unlocked, so their one question serves here too. */
int kui_biometry_platform_kind(void) { return KUI_BIOMETRY_NONE; }

bool kui_biometry_platform_available(void) {
#if defined(SDL_PLATFORM_WINDOWS) || defined(SDL_PLATFORM_ANDROID)
    return true;
#else
    return false;
#endif
}

bool kui_biometry_platform_request(KuiApp handle, const char *reason) {
    KuiAppRec *app = kui_internal_app(handle);
    app->biometry_question = kui_answer_open();
    return kui_system_unlock(app, app->biometry_question, reason);
}
#endif

bool kui_biometry_answered(KuiApp handle, int id, int state, const char *text) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || app->biometry_question == 0 || app->biometry_question != id) return false;
    app->biometry_question = 0;
    kui_biometry_complete(handle, state == KUI_ANSWER_GIVEN    ? KUI_BIOMETRY_SUCCESS
                                  : state == KUI_ANSWER_CLOSED ? KUI_BIOMETRY_FAILED
                                                               : KUI_BIOMETRY_UNAVAILABLE, text);
    return true;
}

int kui_biometry_kind(void) {
    return kui_biometry_platform_kind();
}

bool kui_biometry_available(void) {
    return kui_biometry_platform_available();
}

bool kui_biometry_request(KuiApp handle, const char *reason) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || app->headless || !kui_biometry_available()) {
        if (app != NULL) {
            app->biometry_state = KUI_BIOMETRY_UNAVAILABLE;
        }
        return false;
    }
    if (app->biometry_state == KUI_BIOMETRY_PENDING) {
        return true;
    }
    app->biometry_state = KUI_BIOMETRY_PENDING;
    app->biometry_error[0] = '\0';
    if (!kui_biometry_platform_request(handle, reason != NULL ? reason : "Authenticate")) {
        app->biometry_state = KUI_BIOMETRY_UNAVAILABLE;
        return false;
    }
    return true;
}

int kui_biometry_state(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    return app != NULL ? app->biometry_state : KUI_BIOMETRY_UNAVAILABLE;
}

const char *kui_biometry_error(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    return app != NULL ? app->biometry_error : "";
}

void kui_biometry_complete(KuiApp handle, int state, const char *error) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) {
        return;
    }
    app->biometry_state = state;
    if (error != NULL) {
        SDL_strlcpy(app->biometry_error, error, sizeof(app->biometry_error));
    } else {
        app->biometry_error[0] = '\0';
    }
    kui_wake(handle);
}
