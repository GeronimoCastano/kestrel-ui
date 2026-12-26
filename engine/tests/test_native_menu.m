#import <Cocoa/Cocoa.h>
#include "internal.h"
#include "kui/kui.h"
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static NSMenuItem *comma_item(void) {
    for (NSMenuItem *item in NSApp.mainMenu.itemArray.firstObject.submenu.itemArray)
        if ([item.keyEquivalent isEqualToString:@","]) return item;
    return nil;
}

/* Command-comma opens an app's settings, and an app without settings has no item for it. */
static void test_settings(KuiApp app) {
    CHECK(NSApp.mainMenu.itemArray.firstObject.submenu.numberOfItems > 0);
    CHECK(comma_item() == nil);
    CHECK(kui_native_menu_add(app, "App", "Settings…", ',', KUI_MOD_PRIMARY, 88));
    NSMenuItem *settings = comma_item();
    CHECK([settings.title isEqualToString:@"Settings…"]);
    CHECK(settings.keyEquivalentModifierMask == NSEventModifierFlagCommand);
    NSEvent *press = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
        modifierFlags:NSEventModifierFlagCommand timestamp:0 windowNumber:0 context:nil
        characters:@"," charactersIgnoringModifiers:@"," isARepeat:NO keyCode:43];
    CHECK([NSApp.mainMenu performKeyEquivalent:press]);
    bool opened = false;
    while (kui_event_poll(app, 0.0)) {
        if (kui_event_msg(app) == 88) opened = true;
    }
    CHECK(opened);
}

/* An update item goes under About, and Settings after the line below it, in either order. */
static void test_updates(KuiApp app) {
    CHECK(kui_native_menu_add(app, "About", "Check for Updates…", 0, 0, 89));
}

static void test_order(void) {
    NSMenu *menu = NSApp.mainMenu.itemArray.firstObject.submenu;
    NSInteger check = [menu indexOfItemWithTitle:@"Check for Updates…"];
    NSInteger settings = [menu indexOfItemWithTitle:@"Settings…"];
    CHECK(check == 1);
    CHECK([[menu itemAtIndex:check] keyEquivalent].length == 0);
    CHECK([menu itemAtIndex:check + 1].separatorItem);
    CHECK(settings == check + 2);
    CHECK([menu itemAtIndex:settings + 1].separatorItem);
}

static NSString *title_of(NSMenu *menu, SEL action) {
    for (NSMenuItem *item in menu.itemArray) if (item.action == action) return item.title;
    return nil;
}

/* The framework's items follow the language, the app's own stay, and English comes back. */
static void test_words(KuiApp app) {
    NSMenu *first = NSApp.mainMenu.itemArray.firstObject.submenu;
    NSString *english = title_of(first, @selector(terminate:));
    CHECK([english hasPrefix:@"Quit "]);
    CHECK(kui_native_menu_add(app, "View", "Zoom", 0, 0, 90));
    kui_app_words(app, "Quit {app}\t{app} beenden\nHide Others\tAndere ausblenden\nWindow\tFenster\nMinimize\tIm Dock ablegen\n"
                       "Zoom\tZoomen\nSettings…\tEinstellungen …\nCheck for Updates…\tNach Updates suchen …\nServices\tDienste");
    NSString *name = [english substringFromIndex:5];
    CHECK([title_of(first, @selector(terminate:)) isEqualToString:[name stringByAppendingString:@" beenden"]]);
    CHECK([title_of(first, @selector(hideOtherApplications:)) isEqualToString:@"Andere ausblenden"]);
    CHECK([title_of(NSApp.windowsMenu, @selector(performMiniaturize:)) isEqualToString:@"Im Dock ablegen"]);
    CHECK([comma_item().title isEqualToString:@"Einstellungen …"]);
    CHECK([first indexOfItemWithTitle:@"Nach Updates suchen …"] == 1);
    CHECK([first indexOfItemWithTitle:@"Dienste"] >= 0);
    bool window = false, own = false;
    for (NSMenuItem *item in NSApp.mainMenu.itemArray) {
        if (item.submenu == NSApp.windowsMenu) window = [item.title isEqualToString:@"Fenster"];
        if ([item.title isEqualToString:@"View"]) own = [item.submenu.itemArray.firstObject.title isEqualToString:@"Zoom"];
    }
    CHECK(window);
    CHECK(own);
    /* An app's menu still goes before Window. */
    CHECK(kui_native_menu_add(app, "Go", "Back", 0, 0, 91));
    CHECK(NSApp.mainMenu.itemArray.lastObject.submenu == NSApp.windowsMenu);
    kui_app_words(app, "");
    CHECK([title_of(first, @selector(terminate:)) isEqualToString:english]);
    CHECK([comma_item().title isEqualToString:@"Settings…"]);
    while (kui_event_poll(app, 0.0)) {}
}

int main(void) {
    @autoreleasepool {
        setenv("KUI_HEADLESS", "1", 1);
        KuiApp app = kui_app_create("menu", 320, 200, KUI_APP_HEADLESS);
        CHECK(app != 0);
        test_updates(app);
        test_settings(app);
        test_order();
        test_words(app);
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
        CHECK(comma_item() == nil);
        if (failures == 0) printf("native menu tests passed\n");
        kui_app_destroy(app);
    }
    return failures == 0 ? 0 : 1;
}
