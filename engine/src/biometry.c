#include "internal.h"
#include "kui/kui.h"

int kui_biometry_kind(void) {
    return kui_biometry_platform_kind();
}

bool kui_biometry_available(void) {
    return kui_biometry_platform_available();
}

bool kui_biometry_request(KuiApp handle, const char *reason) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || !kui_biometry_available()) {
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
