#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
__asm__(".linker_option \"-framework\", \"AppKit\"");

#include "../internal.h"
#include "words_apple.h"
#include <limits.h>

static NSMutableArray *g_menu_targets;
/* The name that SDL wrote into About, Hide and Quit. */
static NSString *g_app_name;

@interface KuiMenuItemTarget : NSObject
@property(nonatomic) KuiApp handle;
@property(nonatomic) int message;
/* The English title of an item that the framework adds, which follows the app's language. */
@property(nonatomic, copy) NSString *english;
- (void)invoke:(id)sender;
@end

@implementation KuiMenuItemTarget
- (void)invoke:(id)sender {
    (void)sender;
    if (self.handle != 0) {
        kui_app_post(self.handle, self.message, NULL);
    }
}
@end

static NSMenu *menu_named(NSString *title) {
    NSMenu *main = [NSApp mainMenu];
    if (main == nil) {
        main = [[NSMenu alloc] initWithTitle:@""];
        [NSApp setMainMenu:main];
    }
    for (NSMenuItem *item in main.itemArray) {
        if ([item.title isEqualToString:title] && item.submenu != nil) {
            return item.submenu;
        }
    }
    NSMenuItem *holder = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
    NSMenu *submenu = [[NSMenu alloc] initWithTitle:title];
    holder.submenu = submenu;
    /* An app's own menus go before Window and Help, which macOS keeps last. */
    NSInteger at = main.numberOfItems;
    for (NSInteger i = 0; i < main.numberOfItems; i++) {
        NSMenuItem *existing = [main itemAtIndex:i];
        if (existing.submenu == NSApp.windowsMenu || [existing.title isEqualToString:@"Window"] ||
            [existing.title isEqualToString:@"Help"]) { at = i; break; }
    }
    [main insertItem:holder atIndex:at];
    return submenu;
}

/* SDL's application menu has a Preferences item that does nothing and holds Command-comma. An app
 * without settings shows none, and one with settings adds its own. */
void kui_native_menu_platform_prepare(void) {
    @autoreleasepool {
        NSMenu *menu = NSApp.mainMenu.itemArray.firstObject.submenu;
        for (NSMenuItem *item in [menu.itemArray copy]) {
            if (![item.keyEquivalent isEqualToString:@","] || item.action != nil) continue;
            NSInteger at = [menu indexOfItem:item];
            [menu removeItemAtIndex:at];
            if (at < menu.numberOfItems && [menu itemAtIndex:at].separatorItem) [menu removeItemAtIndex:at];
        }
    }
}

bool kui_native_menu_platform_add(KuiApp handle, const char *menu, const char *item,
                                  int key, int mods, int msg) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || menu == NULL || item == NULL) return false;
    @autoreleasepool {
        NSString *menuTitle = [NSString stringWithUTF8String:menu];
        NSString *itemTitle = [NSString stringWithUTF8String:item];
        /* "App" names the application menu, where macOS keeps Settings, and "About" the place under
         * that menu's About item, where Mac apps put Check for Updates. */
        bool about = [menuTitle isEqualToString:@"About"];
        bool named = about || [menuTitle isEqualToString:@"App"];
        NSMenu *appMenu = named ? NSApp.mainMenu.itemArray.firstObject.submenu : nil;
        if (named && appMenu == nil) return false;
        NSMenu *submenu = appMenu != nil ? appMenu : menu_named(menuTitle);
        KuiMenuItemTarget *target = [KuiMenuItemTarget new];
        target.handle = handle;
        target.message = msg;
        if (named) target.english = itemTitle;
        if (g_menu_targets == nil) g_menu_targets = [NSMutableArray new];
        [g_menu_targets addObject:target];
        NSString *equivalent = @"";
        if (key > 0 && key < 128) {
            equivalent = [[NSString stringWithFormat:@"%c", (char)key] lowercaseString];
        }
        NSMenuItem *entry = [[NSMenuItem alloc] initWithTitle:named ? kui_said(itemTitle, nil) : itemTitle
                                                       action:@selector(invoke:)
                                                keyEquivalent:equivalent];
        entry.target = target;
        NSEventModifierFlags flags = 0;
        if (mods & KUI_MOD_GUI) flags |= NSEventModifierFlagCommand;
        if (mods & KUI_MOD_SHIFT) flags |= NSEventModifierFlagShift;
        if (mods & KUI_MOD_ALT) flags |= NSEventModifierFlagOption;
        if (mods & KUI_MOD_CTRL) flags |= NSEventModifierFlagControl;
        entry.keyEquivalentModifierMask = flags;
        if (appMenu != nil) {
            /* After About, what an app put under it and their separator, where Settings sits in
             * every Mac app. */
            NSInteger line = 0;
            while (line < appMenu.numberOfItems && ![appMenu itemAtIndex:line].separatorItem) line++;
            bool found = line < appMenu.numberOfItems;
            if (about) {
                [appMenu insertItem:entry atIndex:line];
            } else {
                [appMenu insertItem:entry atIndex:found ? line + 1 : line];
                if (found) [appMenu insertItem:[NSMenuItem separatorItem] atIndex:line + 2];
            }
        } else {
            [submenu addItem:entry];
        }
        return true;
    }
}

static NSString *english_title(NSMenuItem *item) {
    if ([item.target isKindOfClass:KuiMenuItemTarget.class]) return ((KuiMenuItemTarget *)item.target).english;
    if (item.submenu != nil && item.submenu == NSApp.servicesMenu) return @"Services";
    if (item.submenu != nil && item.submenu == NSApp.windowsMenu) return @"Window";
    static const struct { const char *action; const char *english; } known[] = {
        {"orderFrontStandardAboutPanel:", "About {app}"}, {"hide:", "Hide {app}"},
        {"hideOtherApplications:", "Hide Others"}, {"unhideAllApplications:", "Show All"},
        {"terminate:", "Quit {app}"}, {"performClose:", "Close"}, {"performMiniaturize:", "Minimize"},
        {"performZoom:", "Zoom"}, {"toggleFullScreen:", "Toggle Full Screen"},
    };
    NSString *action = item.action != NULL ? NSStringFromSelector(item.action) : @"";
    for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++)
        if ([action isEqualToString:@(known[i].action)]) return @(known[i].english);
    return nil;
}

static void rename_items(NSMenu *menu) {
    for (NSMenuItem *item in menu.itemArray) {
        NSString *english = english_title(item);
        if (english == nil || ([english containsString:@"{app}"] && g_app_name == nil)) continue;
        item.title = kui_said(english, g_app_name);
        if (item.submenu != nil) item.submenu.title = item.title;
    }
}

void kui_native_menu_platform_words(void) {
    @autoreleasepool {
        NSMenu *main = NSApp.mainMenu, *first = main.itemArray.firstObject.submenu;
        NSString *about = first.itemArray.firstObject.title;
        if (g_app_name == nil && [about hasPrefix:@"About "]) g_app_name = [[about substringFromIndex:6] copy];
        rename_items(first);
        rename_items(main);
        rename_items(NSApp.windowsMenu);
    }
}

@interface KuiTableSource : NSObject <NSTableViewDataSource, NSTableViewDelegate>
@property(nonatomic, strong) NSArray<NSString *> *items;
@end

@implementation KuiTableSource
- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView {
    (void)tableView;
    return (NSInteger)self.items.count;
}
- (id)tableView:(NSTableView *)tableView objectValueForTableColumn:(NSTableColumn *)column
            row:(NSInteger)row {
    (void)tableView; (void)column;
    return row >= 0 && row < (NSInteger)self.items.count ? self.items[row] : @"";
}
@end

@interface KuiPopupTarget : NSObject
@property(nonatomic) int selected;
@end

@implementation KuiPopupTarget
- (void)choose:(NSMenuItem *)sender {
    self.selected = (int)sender.tag;
}
@end

@interface KuiMacTabTarget : NSObject
@property(nonatomic) KuiApp app;
@property(nonatomic, strong) NSSegmentedControl *tabs;
- (void)changed:(NSSegmentedControl *)sender;
@end

@implementation KuiMacTabTarget
- (void)changed:(NSSegmentedControl *)sender {
    if (self.app != 0) kui_app_post(self.app, 1000 + (int)sender.selectedSegment, NULL);
}
@end


static NSWindow *mac_window(KuiAppRec *app) {
    if (app == NULL || app->window == NULL) return nil;
    return (__bridge NSWindow *)SDL_GetPointerProperty(SDL_GetWindowProperties(app->window),
        SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
}

bool kui_native_platform_haptic(KuiAppRec *app, int style) {
    (void)app;
    NSHapticFeedbackPattern pattern = NSHapticFeedbackPatternGeneric;
    if (style == KUI_HAPTIC_SUCCESS) pattern = NSHapticFeedbackPatternAlignment;
    else if (style == KUI_HAPTIC_WARNING) pattern = NSHapticFeedbackPatternLevelChange;
    else if (style == KUI_HAPTIC_ERROR) pattern = NSHapticFeedbackPatternGeneric;
    [[NSHapticFeedbackManager defaultPerformer] performFeedbackPattern:pattern
        performanceTime:NSHapticFeedbackPerformanceTimeNow];
    return true;
}

bool kui_native_platform_available(KuiAppRec *app, int control) {
    (void)app;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (control == KUI_NATIVE_GLASS) return NSClassFromString(@"NSGlassEffectView") != nil;
    if (control == KUI_NATIVE_BUTTON) {
        if (@available(macOS 26.0, *)) return mac_window(app).contentView != nil;
        return false;
    }
#endif
    return control == KUI_NATIVE_POPUP_MENU || control == KUI_NATIVE_ALERT ||
           control == KUI_NATIVE_PICKER || control == KUI_NATIVE_TOGGLE ||
           control == KUI_NATIVE_LIST || control == KUI_NATIVE_TABS ||
           control == KUI_NATIVE_NOTIFICATION;
}

int kui_native_platform_color(KuiAppRec *app, unsigned int initial) {
    (void)app;
    NSColorWell *well = [[NSColorWell alloc] initWithFrame:NSMakeRect(0, 0, 160, 32)];
    well.color = [NSColor colorWithSRGBRed:((initial >> 16) & 0xFF) / 255.0
                                     green:((initial >> 8) & 0xFF) / 255.0
                                      blue:(initial & 0xFF) / 255.0
                                     alpha:1.0];
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = kui_said(@"Choose a color", nil);
    [alert addButtonWithTitle:kui_said(@"Use Color", nil)];
    [alert addButtonWithTitle:kui_said(@"Cancel", nil)];
    alert.accessoryView = well;
    if ([alert runModal] != NSAlertFirstButtonReturn) return -1;
    NSColor *color = [well.color colorUsingColorSpace:[NSColorSpace sRGBColorSpace]];
    if (color == nil) return -1;
    unsigned int red = (unsigned int)llround(color.redComponent * 255.0);
    unsigned int green = (unsigned int)llround(color.greenComponent * 255.0);
    unsigned int blue = (unsigned int)llround(color.blueComponent * 255.0);
    return (int)(0xFF000000u | (red << 16) | (green << 8) | blue);
}

int kui_native_platform_popup(KuiAppRec *app, const char *items, int x, int y) {
    if (app == NULL || items == NULL || app->window == NULL) return -1;
    @autoreleasepool {
        NSWindow *window = mac_window(app);
        NSView *view = window.contentView;
        if (view == nil) return -1;
        NSMenu *menu = [[NSMenu alloc] initWithTitle:@""];
        KuiPopupTarget *target = [KuiPopupTarget new];
        target.selected = -1;
        NSString *source = [NSString stringWithUTF8String:items];
        NSArray<NSString *> *labels = [source componentsSeparatedByString:@"\n"];
        for (NSInteger index = 0; index < (NSInteger)labels.count; index++) {
            NSString *label = labels[index];
            if (label.length == 0) continue;
            if ([label isEqualToString:@"-"]) {
                [menu addItem:[NSMenuItem separatorItem]];
                continue;
            }
            NSMenuItem *entry = [[NSMenuItem alloc] initWithTitle:label action:@selector(choose:)
                                                    keyEquivalent:@""];
            entry.target = target;
            entry.tag = index;
            [menu addItem:entry];
        }
        if (menu.numberOfItems == 0) return -1;
        if (app->mirrored) {
            menu.userInterfaceLayoutDirection = NSUserInterfaceLayoutDirectionRightToLeft;
        }
        NSPoint point = NSMakePoint((CGFloat)x, view.isFlipped ? (CGFloat)y : view.bounds.size.height - (CGFloat)y);
        [menu popUpMenuPositioningItem:nil atLocation:point inView:view];
        return target.selected;
    }
}

bool kui_native_platform_sheet(KuiAppRec *app, const char *title, const char *body) {
    (void)app; (void)title; (void)body; return false;
}

bool kui_native_platform_window_material(KuiAppRec *app, int material) {
    (void)app; (void)material; return false;
}

int kui_native_platform_picker(KuiAppRec *app, const char *title, const char *items, int initial) {
    if (app == NULL || app->window == NULL || items == NULL) return -1;
    @autoreleasepool {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = title != NULL ? [NSString stringWithUTF8String:title] : @"";
        NSPopUpButton *picker = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 260, 28)
                                                         pullsDown:NO];
        NSString *source = [NSString stringWithUTF8String:items];
        for (NSString *label in [source componentsSeparatedByString:@"\n"]) {
            if (label.length > 0) [picker addItemWithTitle:label];
        }
        if (initial >= 0 && initial < (int)picker.numberOfItems) [picker selectItemAtIndex:initial];
        alert.accessoryView = picker;
        [alert addButtonWithTitle:kui_said(@"OK", nil)];
        [alert addButtonWithTitle:kui_said(@"Cancel", nil)];
        NSModalResponse response = [alert runModal];
        return response == NSAlertFirstButtonReturn ? (int)picker.indexOfSelectedItem : -1;
    }
}

int kui_native_platform_toggle(KuiAppRec *app, const char *title, const char *message, int initial) {
    if (app == NULL || app->window == NULL) return -1;
    @autoreleasepool {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = title != NULL ? [NSString stringWithUTF8String:title] : @"";
        alert.informativeText = message != NULL ? [NSString stringWithUTF8String:message] : @"";
        NSSwitch *toggle = [[NSSwitch alloc] initWithFrame:NSZeroRect];
        toggle.state = initial != 0 ? NSControlStateValueOn : NSControlStateValueOff;
        NSTextField *label = [NSTextField labelWithString:kui_said(@"Enabled", nil)];
        NSStackView *row = [NSStackView stackViewWithViews:@[label, toggle]];
        row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
        row.spacing = 12.0;
        row.edgeInsets = NSEdgeInsetsMake(4.0, 4.0, 4.0, 4.0);
        alert.accessoryView = row;
        [alert addButtonWithTitle:kui_said(@"OK", nil)];
        [alert addButtonWithTitle:kui_said(@"Cancel", nil)];
        NSModalResponse response = [alert runModal];
        return response == NSAlertFirstButtonReturn ? (toggle.state == NSControlStateValueOn) : -1;
    }
}

int kui_native_platform_tabs(KuiAppRec *app, const char *title, const char *items, int initial) {
    if (app == NULL || app->window == NULL || items == NULL) return -1;
    @autoreleasepool {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = title != NULL ? [NSString stringWithUTF8String:title] : @"";
        NSArray<NSString *> *labels = [[NSString stringWithUTF8String:items] componentsSeparatedByString:@"\n"];
        NSSegmentedControl *tabs = [NSSegmentedControl segmentedControlWithLabels:labels
            trackingMode:NSSegmentSwitchTrackingSelectOne target:nil action:nil];
        tabs.frame = NSMakeRect(0, 0, 300, 28);
        if (initial >= 0 && initial < (NSInteger)labels.count) tabs.selectedSegment = initial;
        alert.accessoryView = tabs;
        [alert addButtonWithTitle:kui_said(@"OK", nil)];
        [alert addButtonWithTitle:kui_said(@"Cancel", nil)];
        NSModalResponse response = [alert runModal];
        return response == NSAlertFirstButtonReturn ? (int)tabs.selectedSegment : -1;
    }
}

int kui_native_platform_list(KuiAppRec *app, const char *title, const char *items, int initial) {
    if (app == NULL || app->window == NULL || items == NULL) return -1;
    @autoreleasepool {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = title != NULL ? [NSString stringWithUTF8String:title] : @"";
        NSTableView *table = [[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, 300, 180)];
        NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@"value"];
        column.width = 280;
        [table addTableColumn:column];
        table.headerView = nil;
        table.rowHeight = 24;
        KuiTableSource *source = [KuiTableSource new];
        source.items = [[NSString stringWithUTF8String:items] componentsSeparatedByString:@"\n"];
        table.dataSource = source;
        table.delegate = source;
        if (initial >= 0 && initial < (NSInteger)source.items.count) {
            [table selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)initial]
                byExtendingSelection:NO];
        }
        NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 300, 180)];
        scroll.documentView = table;
        scroll.hasVerticalScroller = YES;
        alert.accessoryView = scroll;
        [alert addButtonWithTitle:kui_said(@"OK", nil)];
        [alert addButtonWithTitle:kui_said(@"Cancel", nil)];
        NSModalResponse response = [alert runModal];
        return response == NSAlertFirstButtonReturn ? (int)table.selectedRow : -1;
    }
}

@interface KuiAXButton : NSAccessibilityElement
@property(nonatomic, strong) NSButton *button;
@end

@implementation KuiAXButton
- (BOOL)accessibilityPerformPress {
    [self.button performClick:nil];
    return YES;
}
@end

static NSRect kui_screen_frame(NSAlert *alert, NSView *view) {
    NSRect local = [view convertRect:view.bounds toView:nil];
    return [alert.window convertRectToScreen:local];
}

static void kui_install_alert_accessibility(NSAlert *alert) {
    NSView *content = alert.window.contentView;
    if (content == nil) return;
    NSMutableArray *children = [NSMutableArray arrayWithCapacity:alert.buttons.count + 2];
    NSRect title = NSMakeRect(20, NSMaxY(content.bounds) - 48, NSWidth(content.bounds) - 40, 22);
    NSAccessibilityElement *titleElement = [NSAccessibilityElement
        accessibilityElementWithRole:NSAccessibilityStaticTextRole
        frame:[alert.window convertRectToScreen:title]
        label:alert.messageText parent:content];
    [children addObject:titleElement];
    if (alert.informativeText.length > 0) {
        NSRect message = NSMakeRect(20, NSMaxY(content.bounds) - 74, NSWidth(content.bounds) - 40, 20);
        NSAccessibilityElement *messageElement = [NSAccessibilityElement
            accessibilityElementWithRole:NSAccessibilityStaticTextRole
            frame:[alert.window convertRectToScreen:message]
            label:alert.informativeText parent:content];
        [children addObject:messageElement];
    }
    for (NSButton *button in alert.buttons) {
        KuiAXButton *element = [[KuiAXButton alloc] init];
        element.button = button;
        [element setAccessibilityRole:NSAccessibilityButtonRole];
        [element setAccessibilityLabel:button.title];
        [element setAccessibilityFrame:kui_screen_frame(alert, button)];
        [element setAccessibilityParent:content];
        [element setAccessibilityEnabled:button.isEnabled];
        [children addObject:element];
    }
    [content setAccessibilityChildren:children];
}

static void kui_dump_alert_accessibility(NSAlert *alert, const char *path) {
    FILE *file = fopen(path, "w");
    if (file == NULL) return;
    NSView *content = alert.window.contentView;
    for (NSAccessibilityElement *element in [content accessibilityChildren]) {
        NSString *role = [element accessibilityRole];
        NSString *label = [element accessibilityLabel];
        NSRect frame = [element accessibilityFrame];
        fprintf(file, "%s\t%s\t%.0f,%.0f,%.0f,%.0f\n",
                role != nil ? [role UTF8String] : "nil",
                label != nil ? [label UTF8String] : "",
                frame.origin.x, frame.origin.y, frame.size.width, frame.size.height);
    }
    fclose(file);
}

int kui_native_platform_alert(KuiAppRec *app, const char *title, const char *message,
                              const char *buttons) {
    if (app == NULL || app->window == NULL) return -1;
    @autoreleasepool {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = title != NULL ? [NSString stringWithUTF8String:title] : @"";
        alert.informativeText = message != NULL ? [NSString stringWithUTF8String:message] : @"";
        NSString *source = buttons != NULL ? [NSString stringWithUTF8String:buttons] : @"OK";
        NSArray<NSString *> *labels = [source componentsSeparatedByString:@"|"];
        if (labels.count == 0) labels = @[@"OK"];
        for (NSString *label in labels) {
            if (label.length > 0) [alert addButtonWithTitle:label];
        }
        const char *dump = getenv("KUI_MACOS_AX_DUMP");
        if (dump != NULL) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 250 * NSEC_PER_MSEC),
                           dispatch_get_main_queue(), ^{
                kui_install_alert_accessibility(alert);
                kui_dump_alert_accessibility(alert, dump);
                [NSApp abortModal];
                [alert.window close];
            });
        }
        NSModalResponse response = [alert runModal];
        NSInteger index = response - NSAlertFirstButtonReturn;
        return index >= 0 ? (int)index : -1;
    }
}

void kui_native_menu_platform_clear(KuiApp handle) {
    @autoreleasepool {
        NSMenu *main = NSApp.mainMenu;
        for (NSMenuItem *holder in [main.itemArray copy]) {
            for (NSMenuItem *item in [holder.submenu.itemArray copy]) {
                if (![item.target isKindOfClass:[KuiMenuItemTarget class]]) continue;
                KuiMenuItemTarget *target = item.target;
                if (target.handle != handle) continue;
                target.handle = 0;
                item.target = nil;
                [g_menu_targets removeObjectIdenticalTo:target];
                [holder.submenu removeItem:item];
            }
            if (holder.submenu != nil && holder.submenu.numberOfItems == 0)
                [main removeItem:holder];
        }
        if (main.numberOfItems == 0) NSApp.mainMenu = nil;
    }
}

bool kui_native_platform_tabbar_show(KuiAppRec *app, const char *items, int selected) {
    NSWindow *window = mac_window(app);
    if (window == nil || items == NULL) return false;
    kui_native_platform_tabbar_hide(app);
    NSArray<NSString *> *labels = [[NSString stringWithUTF8String:items]
        componentsSeparatedByString:@"\n"];
    if (labels.count == 0) return false;
    NSSegmentedControl *tabs = [NSSegmentedControl segmentedControlWithLabels:labels
        trackingMode:NSSegmentSwitchTrackingSelectOne target:nil action:nil];
    KuiMacTabTarget *target = [KuiMacTabTarget new];
    target.tabs = tabs;
    app->native_tabbar = (__bridge_retained void *)target;
    target.app = app->handle;
    tabs.target = target;
    tabs.action = @selector(changed:);
    if (selected >= 0 && (NSUInteger)selected < labels.count) {
        tabs.selectedSegment = selected;
    }
    NSView *content = window.contentView;
    tabs.frame = NSMakeRect(0, 0, content.bounds.size.width, 40);
    tabs.autoresizingMask = NSViewWidthSizable | NSViewMaxYMargin;
    [content addSubview:tabs];
    return true;
}

void kui_native_platform_tabbar_hide(KuiAppRec *app) {
    if (app == NULL || app->native_tabbar == NULL) return;
    KuiMacTabTarget *target = (__bridge_transfer KuiMacTabTarget *)app->native_tabbar;
    app->native_tabbar = NULL;
    target.app = 0;
    target.tabs.target = nil;
    [target.tabs removeFromSuperview];
    target.tabs = nil;
}

int kui_native_platform_tabbar_height(KuiAppRec *app) {
    return app != NULL && app->native_tabbar != NULL ? 40 : 0;
}

/* Holds a native control with room around it for the glass rim and shadow. Clicks in that room go
 * to the app's own view beneath, as a CSS box shadow takes no clicks. */
@interface KuiMacControlHost : NSView
@end

@implementation KuiMacControlHost
- (NSView *)hitTest:(NSPoint)point {
    NSView *hit = [super hitTest:point];
    return hit == self ? nil : hit;
}
@end

@interface KuiMacNativeButton : NSObject
@property(nonatomic) KuiApp app;
@property(nonatomic) int message;
@property(nonatomic) BOOL requested;
@property(nonatomic, strong) NSView *clipView;
@property(nonatomic, strong) NSButton *button;
@property(nonatomic, strong) NSView *surface;
@property(nonatomic, strong) NSArray<KuiMacNativeButton *> *items;
@property(nonatomic, copy) NSString *groupSpec;
- (void)invoke:(id)sender;
@end

@implementation KuiMacNativeButton
- (void)invoke:(id)sender {
    (void)sender;
    if (self.app != 0) kui_app_post(self.app, self.message, NULL);
}
@end

@interface KuiMacGroupButton : NSButton
@property(nonatomic, strong) NSTrackingArea *hoverTracking;
@end

@implementation KuiMacGroupButton
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (self.hoverTracking != nil) [self removeTrackingArea:self.hoverTracking];
    self.hoverTracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
        owner:self userInfo:nil];
    [self addTrackingArea:self.hoverTracking];
}
- (void)mouseEntered:(NSEvent *)event {
    (void)event;
    if (self.enabled) {
        self.layer.cornerRadius = MIN(self.bounds.size.width, self.bounds.size.height) * 0.5;
        self.layer.backgroundColor = [[NSColor.labelColor colorWithAlphaComponent:0.11] CGColor];
    }
}
- (void)mouseExited:(NSEvent *)event {
    (void)event;
    self.layer.backgroundColor = NSColor.clearColor.CGColor;
}
@end

static NSMutableDictionary<NSString *, KuiMacNativeButton *> *mac_buttons(KuiAppRec *app, BOOL create) {
    if (app == NULL) return nil;
    if (app->native_buttons == NULL && create)
        app->native_buttons = (__bridge_retained void *)[NSMutableDictionary dictionary];
    return (__bridge NSMutableDictionary<NSString *, KuiMacNativeButton *> *)app->native_buttons;
}

bool kui_native_platform_button(KuiAppRec *app, const char *key, const char *symbol, const char *label,
                                int style, uint32_t tint, int msg) {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        NSView *content = mac_window(app).contentView;
        if (content == nil || key == NULL || symbol == NULL || label == NULL) return false;
        NSString *name = [NSString stringWithUTF8String:key];
        NSString *glyph = [NSString stringWithUTF8String:symbol];
        NSString *title = [NSString stringWithUTF8String:label];
        if (name.length == 0 || glyph == nil || title == nil) return false;
        /* An unchanged button keeps its image and title: rebuilding them each frame would
         * rasterize the symbol again at the frame rate. */
        NSString *spec = [NSString stringWithFormat:@"%@\x1f%@\x1f%d\x1f%08x", glyph, title, style, tint];
        KuiMacNativeButton *existing = mac_buttons(app, NO)[name];
        if (existing != nil && existing.surface == nil && [existing.groupSpec isEqualToString:spec]) {
            existing.app = app->handle;
            existing.message = msg;
            existing.requested = YES;
            return true;
        }
        NSImage *image = glyph.length ? [NSImage imageWithSystemSymbolName:glyph accessibilityDescription:title] : nil;
        if ((glyph.length && image == nil) || (!glyph.length && !title.length)) return false;
        NSMutableDictionary<NSString *, KuiMacNativeButton *> *table = mac_buttons(app, YES);
        KuiMacNativeButton *record = table[name];
        if (record != nil && record.surface != nil) return false;
        if (record == nil) {
            record = [KuiMacNativeButton new];
            record.clipView = [[KuiMacControlHost alloc] initWithFrame:NSZeroRect];
            record.clipView.wantsLayer = YES;
            record.clipView.layer.masksToBounds = YES;
            record.button = [[NSButton alloc] initWithFrame:NSZeroRect];
            record.button.target = record;
            record.button.action = @selector(invoke:);
            [record.clipView addSubview:record.button];
            [content addSubview:record.clipView];
            table[name] = record;
        }
        record.app = app->handle;
        record.message = msg;
        record.requested = YES;
        record.button.bezelStyle = NSBezelStyleGlass;
        record.button.title = image == nil ? title : @"";
        record.button.image = image;
        record.button.imagePosition = image == nil ? NSNoImage : NSImageOnly;
        NSColor *color = tint != 0
            ? [NSColor colorWithSRGBRed:((tint >> 24) & 255) / 255.0 green:((tint >> 16) & 255) / 255.0
                                  blue:((tint >> 8) & 255) / 255.0 alpha:(tint & 255) / 255.0] : nil;
        record.button.bezelColor = style == 1 ? color : nil;
        NSFont *font = [NSFont systemFontOfSize:NSFont.systemFontSize weight:style == 2 ? NSFontWeightSemibold : NSFontWeightRegular];
        record.button.font = font;
        if (image == nil && (style == 1 || color != nil)) {
            record.button.attributedTitle = [[NSAttributedString alloc] initWithString:title attributes:@{
                NSForegroundColorAttributeName: style == 1 ? NSColor.whiteColor : color,
                NSFontAttributeName: font
            }];
        }
        [record.button setAccessibilityLabel:title];
        record.groupSpec = spec;
        return true;
    }
#endif
    (void)app; (void)key; (void)symbol; (void)label; (void)style; (void)tint; (void)msg;
    return false;
}

#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
/* An icon followed by a small chevron, as one template image so the button tints both. */
static NSImage *mac_menu_symbol(NSImage *icon, NSString *title) {
    NSImageSymbolConfiguration *small = [NSImageSymbolConfiguration configurationWithPointSize:8.5
                                                                                        weight:NSFontWeightSemibold];
    NSImage *chevron = [[NSImage imageWithSystemSymbolName:@"chevron.down" accessibilityDescription:nil]
                        imageWithSymbolConfiguration:small];
    if (chevron == nil) return icon;
    const CGFloat gap = 3.0;
    NSSize a = icon.size, b = chevron.size;
    NSSize size = NSMakeSize(ceil(a.width + gap + b.width), ceil(MAX(a.height, b.height)));
    NSImage *image = [NSImage imageWithSize:size flipped:NO drawingHandler:^BOOL(NSRect rect) {
        (void)rect;
        [icon drawInRect:NSMakeRect(0, (size.height - a.height) / 2.0, a.width, a.height)];
        [chevron drawInRect:NSMakeRect(a.width + gap, (size.height - b.height) / 2.0, b.width, b.height)];
        return YES;
    }];
    image.template = YES;
    image.accessibilityDescription = title;
    return image;
}
#endif

bool kui_native_platform_button_group(KuiAppRec *app, const char *key, const char *symbols,
                                      const char *labels, uint32_t tint, int first_msg, int step) {
    (void)tint; /* AppKit colours them with the accent of the system */
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        NSView *content = mac_window(app).contentView;
        if (content == nil || key == NULL || symbols == NULL || labels == NULL || first_msg <= 0 || step <= 0 || first_msg > INT_MAX - 7 * step) return false;
        NSString *name = [NSString stringWithUTF8String:key];
        NSString *symbolsString = [NSString stringWithUTF8String:symbols];
        NSString *labelsString = [NSString stringWithUTF8String:labels];
        if (name.length == 0 || symbolsString == nil || labelsString == nil) return false;
        NSArray<NSString *> *names = [symbolsString componentsSeparatedByString:@"\n"];
        NSArray<NSString *> *titles = [labelsString componentsSeparatedByString:@"\n"];
        if (names.count == 0 || names.count > 8 || names.count != titles.count) return false;
        NSString *spec = [NSString stringWithFormat:@"%@\x1f%@", symbolsString, labelsString];
        KuiMacNativeButton *existing = mac_buttons(app, NO)[name];
        if (existing.surface != nil && [existing.groupSpec isEqualToString:spec]) {
            existing.app = app->handle;
            for (NSUInteger i = 0; i < existing.items.count; i++) {
                existing.items[i].app = app->handle;
                existing.items[i].message = first_msg + (int)i * step;
            }
            existing.requested = YES;
            return true;
        }
        NSMutableArray<NSImage *> *images = [NSMutableArray arrayWithCapacity:names.count];
        for (NSUInteger i = 0; i < names.count; i++) {
            if (names[i].length == 0 || titles[i].length == 0) return false;
            /* "symbol|menu" marks a segment that opens a menu: AppKit draws those with a small
             * disclosure chevron after the icon, as a compact call button does. */
            NSString *symbol = names[i];
            BOOL menu = [symbol hasSuffix:@"|menu"];
            if (menu) symbol = [symbol substringToIndex:symbol.length - 5];
            NSImage *image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:titles[i]];
            if (image == nil) return false;
            if (menu) image = mac_menu_symbol(image, titles[i]);
            if (image == nil) return false;
            [images addObject:image];
        }
        NSMutableDictionary<NSString *, KuiMacNativeButton *> *table = mac_buttons(app, YES);
        KuiMacNativeButton *record = table[name];
        if (record != nil && record.button != nil) return false;
        if (record == nil) {
            record = [KuiMacNativeButton new];
            record.clipView = [[KuiMacControlHost alloc] initWithFrame:NSZeroRect];
            record.clipView.wantsLayer = YES;
            record.clipView.layer.masksToBounds = YES;
            NSGlassEffectView *surface = [[NSGlassEffectView alloc] initWithFrame:NSZeroRect];
            surface.style = NSGlassEffectViewStyleRegular;
            surface.cornerRadius = 18.0;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 270000
            if (@available(macOS 27.0, *)) surface.effectIsInteractive = YES;
#endif
            surface.contentView = [[NSView alloc] initWithFrame:NSZeroRect];
            record.surface = surface;
            [record.clipView addSubview:surface];
            [content addSubview:record.clipView];
            table[name] = record;
        }
        if (![record.groupSpec isEqualToString:spec]) {
            for (KuiMacNativeButton *item in record.items) {
                item.app = 0;
                item.button.target = nil;
                [item.button removeFromSuperview];
            }
            NSMutableArray<KuiMacNativeButton *> *items = [NSMutableArray arrayWithCapacity:names.count];
            NSView *holder = ((NSGlassEffectView *)record.surface).contentView;
            for (NSUInteger i = 0; i < names.count; i++) {
                KuiMacNativeButton *item = [KuiMacNativeButton new];
                item.button = [[KuiMacGroupButton alloc] initWithFrame:NSZeroRect];
                item.button.image = images[i];
                item.button.target = item;
                item.button.action = @selector(invoke:);
                item.button.bordered = NO;
                item.button.imagePosition = NSImageOnly;
                item.button.wantsLayer = YES;
                [item.button setAccessibilityLabel:titles[i]];
                [holder addSubview:item.button];
                [items addObject:item];
            }
            record.items = items;
            record.groupSpec = spec;
        }
        record.app = app->handle;
        for (NSUInteger i = 0; i < record.items.count; i++) {
            record.items[i].app = app->handle;
            record.items[i].message = first_msg + (int)i * step;
        }
        record.requested = YES;
        return true;
    }
#endif
    (void)app; (void)key; (void)symbols; (void)labels; (void)first_msg; (void)step;
    return false;
}

/* Room around a native control for the glass rim and shadow AppKit draws outside its frame. */
#define KUI_GLASS_OVERFLOW 12.0

void kui_native_platform_sync_buttons(KuiAppRec *app) {
    NSView *content = mac_window(app).contentView;
    for (NSString *name in mac_buttons(app, NO)) {
        KuiMacNativeButton *record = mac_buttons(app, NO)[name];
        KuiNode handle = record.requested ? kui_node_find(record.app, name.UTF8String) : 0;
        int index = handle ? (int)(handle & 0xffffffffLL) - 1 : -1;
        BOOL shown = content != nil && index >= 0 && index < app->node_count && app->nodes[index].used;
        NSRect rect = NSZeroRect, visible = NSZeroRect;
        BOOL enabled = YES;
        if (shown) {
            KuiNodeRec *node = &app->nodes[index];
            rect = NSMakeRect(node->x, node->y, node->w, node->h);
            /* Liquid Glass draws its rim and shadow past the control's frame, as a CSS box shadow
             * paints past its box. Only the window and clipping ancestors cut it, never the
             * control's own box: clipping there flattened the sides of a circle. */
            NSRect window = NSMakeRect(0, 0, content.bounds.size.width, content.bounds.size.height);
            NSRect core = NSIntersectionRect(rect, window);
            visible = NSIntersectionRect(NSInsetRect(rect, -KUI_GLASS_OVERFLOW, -KUI_GLASS_OVERFLOW), window);
            for (int i = index; i >= 0 && shown; i = app->nodes[i].parent) {
                KuiNodeRec *ancestor = &app->nodes[i];
                if (ancestor->hidden || ancestor->inert || ancestor->style.opacity <= 0.0) shown = NO;
                if (ancestor->disabled) enabled = NO;
                if (ancestor->clip && i != index) {
                    NSRect clip = NSMakeRect(ancestor->x, ancestor->y, ancestor->w, ancestor->h);
                    visible = NSIntersectionRect(visible, clip);
                    core = NSIntersectionRect(core, clip);
                }
            }
            shown = shown && !NSIsEmptyRect(core);
        }
        if (shown) {
            CGFloat y = content.isFlipped ? visible.origin.y : content.bounds.size.height - NSMaxY(visible);
            record.clipView.frame = NSMakeRect(visible.origin.x, y, visible.size.width, visible.size.height);
            CGFloat buttonY = NSMaxY(visible) - NSMaxY(rect);
            NSRect frame = NSMakeRect(rect.origin.x - visible.origin.x, buttonY, rect.size.width, rect.size.height);
            if (record.surface != nil) {
                record.surface.frame = frame;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
                if (@available(macOS 26.0, *)) {
                    NSView *holder = ((NSGlassEffectView *)record.surface).contentView;
                    holder.frame = record.surface.bounds;
                    CGFloat width = rect.size.width / record.items.count;
                    for (NSUInteger i = 0; i < record.items.count; i++) {
                        NSButton *button = record.items[i].button;
                        button.frame = NSMakeRect(i * width, 0, width, rect.size.height);
                        button.enabled = enabled;
                    }
                }
#endif
            } else {
                record.button.frame = frame;
                record.button.enabled = enabled;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
                if (@available(macOS 26.0, *)) {
                    /* Size the glass to the node, the way CSS sizes a button: an icon in a
                     * square box is a circle, anything else a capsule. */
                    CGFloat side = rect.size.height;
                    BOOL circle = record.button.image != nil && fabs(rect.size.width - side) < 1.0;
                    record.button.borderShape = circle ? NSControlBorderShapeCircle : NSControlBorderShapeCapsule;
                    record.button.controlSize = side >= 34.0 ? NSControlSizeExtraLarge
                                              : side >= 28.0 ? NSControlSizeLarge : NSControlSizeRegular;
                    if (record.button.image != nil)
                        record.button.symbolConfiguration =
                            [NSImageSymbolConfiguration configurationWithPointSize:round(side * 0.42)
                                                                            weight:NSFontWeightRegular];
                }
#endif
            }
        }
        record.clipView.hidden = !shown;
        record.requested = NO;
    }
}

void kui_native_platform_buttons_clear(KuiAppRec *app) {
    if (app == NULL || app->native_buttons == NULL) return;
    NSMutableDictionary<NSString *, KuiMacNativeButton *> *table = (__bridge_transfer id)app->native_buttons;
    app->native_buttons = NULL;
    for (KuiMacNativeButton *record in table.allValues) {
        record.app = 0;
        record.button.target = nil;
        for (KuiMacNativeButton *item in record.items) { item.app = 0; item.button.target = nil; }
        [record.clipView removeFromSuperview];
    }
    [table removeAllObjects];
}

bool kui_native_platform_date_picker(KuiAppRec *app, const char *key, int mode, int date, int time, int msg) {
    (void)app; (void)key; (void)mode; (void)date; (void)time; (void)msg;
    return false;
}

int kui_native_platform_date_value(KuiAppRec *app, const char *key) { (void)app; (void)key; return -1; }

int kui_native_platform_time_value(KuiAppRec *app, const char *key) { (void)app; (void)key; return -1; }

void kui_native_platform_sync_date_pickers(KuiAppRec *app) { (void)app; }

void kui_native_platform_date_pickers_clear(KuiAppRec *app) { (void)app; }

bool kui_native_platform_switch(KuiAppRec *app, const char *key, bool on, uint32_t tint, int msg) {
    (void)app; (void)key; (void)on; (void)tint; (void)msg;
    return false;
}

void kui_native_platform_sync_switches(KuiAppRec *app) { (void)app; }
void kui_native_platform_commit(KuiAppRec *app) { (void)app; }

void kui_native_platform_switches_clear(KuiAppRec *app) { (void)app; }
