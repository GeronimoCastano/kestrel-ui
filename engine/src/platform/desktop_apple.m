/* macOS: shortcuts for every program, the icon in the menu bar, and opening at login. */
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#import <ServiceManagement/ServiceManagement.h>
#include "../desktop.h"
#include "words_apple.h"
__asm__(".linker_option \"-framework\", \"Carbon\"");
__asm__(".linker_option \"-framework\", \"ServiceManagement\"");

/* The Mac's number for each key, from SDL's 4 (A) to 82 (up). -1: a Mac has no such key. */
static const short keys_of_mac[] = {
    0, 11, 8, 2, 14, 3, 5, 4, 34, 38, 40, 37, 46, 45, 31, 35, 12, 15, 1, 17, 32, 9, 13, 7, 16, 6, /* A to Z */
    18, 19, 20, 21, 23, 22, 26, 28, 25, 29, /* 1 to 0 */
    36, 53, 51, 48, 49, 27, 24, 33, 30, 42, 42, 41, 39, 50, 43, 47, 44, -1, /* Enter to Caps Lock */
    122, 120, 99, 118, 96, 97, 98, 100, 101, 109, 103, 111, -1, -1, -1, /* F1 to Pause */
    114, 115, 116, 117, 119, 121, 124, 123, 125, 126, /* Insert to Up */
};

static EventHotKeyRef g_asked[KUI_HOTKEYS];
static KuiApp g_app;

static OSStatus pressed(EventHandlerCallRef next, EventRef event, void *data) {
    (void)next; (void)data;
    EventHotKeyID id;
    if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, NULL, sizeof(id), NULL, &id) != noErr)
        return eventNotHandledErr;
    kui_desktop_command(g_app, (int)id.id);
    return noErr;
}

void kui_desktop_hotkeys(KuiAppRec *app, KuiHotkey *keys, int count) {
    static bool listening;
    if (!listening && count > 0) {
        EventTypeSpec kind = {kEventClassKeyboard, kEventHotKeyPressed};
        listening = InstallEventHandler(GetEventDispatcherTarget(), pressed, 1, &kind, NULL, NULL) == noErr;
    }
    g_app = app->handle;
    for (int i = 0; i < KUI_HOTKEYS; i++) {
        if (g_asked[i] != NULL) UnregisterEventHotKey(g_asked[i]);
        g_asked[i] = NULL;
    }
    for (int i = 0; i < count; i++) {
        /* The key that types the letter now, which is another one on some keyboards. */
        int scan = keys[i].typed != 0 ? (int)SDL_GetScancodeFromKey((SDL_Keycode)keys[i].typed, NULL) : 0;
        if (scan == 0) scan = keys[i].scan;
        int code = scan >= 4 && scan < 4 + (int)SDL_arraysize(keys_of_mac) ? keys_of_mac[scan - 4] : -1;
        UInt32 mods = cmdKey | ((keys[i].mods & KUI_MOD_SHIFT) != 0 ? shiftKey : 0) |
                      ((keys[i].mods & KUI_MOD_ALT) != 0 ? optionKey : 0);
        EventHotKeyID id = {'kui ', (UInt32)i};
        /* Exclusive, so a shortcut that another app has is refused instead of running both. */
        keys[i].refused = !listening || code < 0 ||
            RegisterEventHotKey((UInt32)code, mods, id, GetEventDispatcherTarget(), kEventHotKeyExclusive, &g_asked[i]) != noErr;
    }
}

@interface KuiTray : NSObject
@property(nonatomic) KuiApp app;
@property(nonatomic, strong) NSStatusItem *icon;
@end

@implementation KuiTray
- (void)choose:(NSMenuItem *)item { kui_desktop_command(self.app, KUI_TRAY_FIRST + (int)item.tag); }
- (void)open:(id)sender {
    (void)sender;
    kui_open_push(self.app, "");
}
- (void)quit:(id)sender {
    (void)sender;
    SDL_PushEvent(&(SDL_Event){.type = SDL_EVENT_QUIT});
}
/* A press on the app's icon in the Dock. */
- (void)reopen:(NSAppleEventDescriptor *)event with:(NSAppleEventDescriptor *)answer {
    (void)event; (void)answer;
    kui_open_push(self.app, "");
}
@end

static KuiTray *g_tray;

static KuiTray *tray(KuiAppRec *app) {
    if (g_tray == nil) g_tray = [KuiTray new];
    g_tray.app = app->handle;
    return g_tray;
}

void kui_desktop_keep(KuiAppRec *app) {
    [NSAppleEventManager.sharedAppleEventManager setEventHandler:tray(app) andSelector:@selector(reopen:with:)
                                                   forEventClass:kCoreEventClass andEventID:kAEReopenApplication];
}

/* A black picture is one that the menu bar may colour, as those of the system are. */
static bool one_colour(NSImage *image) {
    NSBitmapImageRep *picture = [NSBitmapImageRep imageRepWithData:image.TIFFRepresentation];
    for (NSInteger y = 0; y < picture.pixelsHigh; y++)
        for (NSInteger x = 0; x < picture.pixelsWide; x++) {
            NSColor *colour = [[picture colorAtX:x y:y] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
            if (colour.alphaComponent > 0.1 && colour.redComponent + colour.greenComponent + colour.blueComponent > 0.15) return false;
        }
    return picture != nil;
}

bool kui_desktop_tray(KuiAppRec *app, const char *icon, const char *items) {
    @autoreleasepool {
        KuiTray *target = tray(app);
        if (items == NULL) {
            if (target.icon != nil) [NSStatusBar.systemStatusBar removeStatusItem:target.icon];
            target.icon = nil;
            return true;
        }
        if (target.icon == nil) target.icon = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
        NSImage *image = icon != NULL ? [[NSImage alloc] initWithContentsOfFile:@(icon)] : nil;
        if (image != nil) image.template = one_colour(image);
        else image = [NSApp.applicationIconImage copy];
        image.size = NSMakeSize(18, 18);
        NSString *title = @(SDL_GetWindowTitle(app->window));
        target.icon.button.image = image;
        target.icon.button.toolTip = title;
        target.icon.button.accessibilityLabel = title;
        NSMenu *menu = [NSMenu new];
        [menu addItemWithTitle:kui_said(@"Open {app}", title) action:@selector(open:) keyEquivalent:@""];
        [menu addItem:NSMenuItem.separatorItem];
        int index = 0;
        for (NSString *name in [@(items) componentsSeparatedByString:@"\n"]) {
            if (name.length == 0) continue;
            [menu addItemWithTitle:name action:@selector(choose:) keyEquivalent:@""].tag = index++;
        }
        if (index > 0) [menu addItem:NSMenuItem.separatorItem];
        [menu addItemWithTitle:kui_said(@"Quit {app}", title) action:@selector(quit:) keyEquivalent:@""];
        for (NSMenuItem *item in menu.itemArray) item.target = target;
        target.icon.menu = menu;
        return true;
    }
}

static bool packaged(const char *program) { return strstr(program, ".app/Contents/MacOS/") != NULL; }

const char *kui_desktop_login_set(const char *program, bool on) {
    if (!packaged(program)) return "only a packaged app can open at login";
    if (@available(macOS 13.0, *)) {
        SMAppService *service = SMAppService.mainAppService;
        if (on) [service registerAndReturnError:NULL];
        else if (service.status != SMAppServiceStatusNotRegistered) [service unregisterAndReturnError:NULL];
        if (on && service.status == SMAppServiceStatusRequiresApproval)
            return "System Settings must allow it first, under General and Login Items";
        if ((service.status == SMAppServiceStatusEnabled) != on) return "macOS refused";
        return NULL;
    }
    return "opening at login needs macOS 13";
}

bool kui_desktop_login(const char *program) {
    if (@available(macOS 13.0, *)) return packaged(program) && SMAppService.mainAppService.status == SMAppServiceStatusEnabled;
    return false;
}
