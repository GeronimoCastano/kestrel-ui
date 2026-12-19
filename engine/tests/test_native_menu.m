#import <Cocoa/Cocoa.h>
#include "internal.h"
#include "kui/kui.h"
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void) {
    @autoreleasepool {
        setenv("KUI_HEADLESS", "1", 1);
        KuiApp app = kui_app_create("menu", 320, 200, KUI_APP_HEADLESS);
        CHECK(app != 0);
        CHECK(kui_native_menu_add(app, "Kestrel", "Save", 's', KUI_MOD_GUI, 77));
        NSMenu *main = [NSApp mainMenu];
        CHECK(main != nil);
        NSMenuItem *holder = nil;
        for (NSMenuItem *item in main.itemArray) {
            if ([item.title isEqualToString:@"Kestrel"]) holder = item;
        }
        CHECK(holder != nil && holder.submenu != nil);
        NSMenuItem *save = nil;
        for (NSMenuItem *item in holder.submenu.itemArray) {
            if ([item.title isEqualToString:@"Save"]) save = item;
        }
        CHECK(save != nil);
        CHECK([[save keyEquivalent] isEqualToString:@"s"]);
        CHECK([save keyEquivalentModifierMask] & NSEventModifierFlagCommand);
        [save.target performSelector:save.action withObject:save];
        bool delivered = false;
        while (kui_event_poll(app, 0.0)) {
            if (kui_event_msg(app) == 77) delivered = true;
        }
        CHECK(delivered);
        kui_native_menu_clear(app);
        NSMenu *cleared = [NSApp mainMenu];
        bool still_there = false;
        for (NSMenuItem *item in cleared.itemArray) {
            if ([item.title isEqualToString:@"Kestrel"]) still_there = true;
        }
        CHECK(!still_there);
        printf("native menu tests passed\n");
        kui_app_destroy(app);
    }
    return failures == 0 ? 0 : 1;
}
