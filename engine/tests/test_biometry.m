#import <Foundation/Foundation.h>
#include "internal.h"
#include "kui/kui.h"
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void) {
    @autoreleasepool {
        setenv("KUI_HEADLESS", "1", 1);
        KuiApp app = kui_app_create("biometry", 320, 200, KUI_APP_HEADLESS);
        CHECK(app != 0);
        int kind = kui_biometry_kind();
        CHECK(kind == KUI_BIOMETRY_NONE || kind == KUI_BIOMETRY_TOUCH_ID || kind == KUI_BIOMETRY_FACE_ID);
        bool available = kui_biometry_available();
        CHECK(kui_biometry_state(app) == KUI_BIOMETRY_IDLE);
        kui_biometry_complete(app, KUI_BIOMETRY_SUCCESS, "");
        CHECK(kui_biometry_state(app) == KUI_BIOMETRY_SUCCESS);
        kui_biometry_complete(app, KUI_BIOMETRY_FAILED, "canceled");
        CHECK(kui_biometry_state(app) == KUI_BIOMETRY_FAILED);
        CHECK(strcmp(kui_biometry_error(app), "canceled") == 0);
        printf("biometry tests passed (kind=%d available=%d)\n", kind, available ? 1 : 0);
        kui_app_destroy(app);
    }
    return failures == 0 ? 0 : 1;
}
