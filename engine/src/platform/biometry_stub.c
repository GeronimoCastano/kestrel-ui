#include "../internal.h"

int kui_biometry_platform_kind(void) {
    return KUI_BIOMETRY_NONE;
}

bool kui_biometry_platform_available(void) {
    return false;
}

bool kui_biometry_platform_request(KuiApp app, const char *reason) {
    (void)app;
    (void)reason;
    return false;
}
