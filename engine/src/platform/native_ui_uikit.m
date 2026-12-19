#import <UIKit/UIKit.h>
#import <QuartzCore/CAMetalLayer.h>
#import <UserNotifications/UserNotifications.h>
#if __has_include(<UIKit/UIGlassEffect.h>)
#import <UIKit/UIGlassEffect.h>
#define KUI_UIKIT_HAS_GLASS 1
#else
#define KUI_UIKIT_HAS_GLASS 0
#endif
#include "../internal.h"

static UIViewController *kui_root_view_controller(KuiAppRec *app) {
    if (app == NULL || app->window == NULL) return nil;
    UIWindow *window = (__bridge UIWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    UIViewController *controller = window.rootViewController;
    while (controller.presentedViewController != nil) controller = controller.presentedViewController;
    return controller;
}

bool kui_native_platform_haptic(KuiAppRec *app, int style) {
    (void)app;
    if (style == KUI_HAPTIC_SUCCESS || style == KUI_HAPTIC_WARNING || style == KUI_HAPTIC_ERROR) {
        UINotificationFeedbackType feedback = UINotificationFeedbackTypeSuccess;
        if (style == KUI_HAPTIC_WARNING) feedback = UINotificationFeedbackTypeWarning;
        else if (style == KUI_HAPTIC_ERROR) feedback = UINotificationFeedbackTypeError;
        UINotificationFeedbackGenerator *generator = [UINotificationFeedbackGenerator new];
        [generator prepare];
        [generator notificationOccurred:feedback];
        return true;
    }
    UIImpactFeedbackStyle feedback = UIImpactFeedbackStyleLight;
    if (style == KUI_HAPTIC_MEDIUM) feedback = UIImpactFeedbackStyleMedium;
    else if (style == KUI_HAPTIC_HEAVY) feedback = UIImpactFeedbackStyleHeavy;
    UIImpactFeedbackGenerator *generator = [[UIImpactFeedbackGenerator alloc] initWithStyle:feedback];
    [generator prepare];
    [generator impactOccurred];
    return true;
}

static BOOL kui_native_buttons_supported(void) {
#if KUI_UIKIT_HAS_GLASS
    if (@available(iOS 26.0, *)) return YES;
#endif
    return NO;
}

bool kui_native_platform_available(KuiAppRec *app, int control) {
    (void)app;
    if (control == KUI_NATIVE_BUTTON) return kui_native_buttons_supported();
    if (control == KUI_NATIVE_DATE_PICKER) return YES;
    if (control == KUI_NATIVE_SWITCH) return YES;
    return control == KUI_NATIVE_ALERT || control == KUI_NATIVE_PICKER ||
           control == KUI_NATIVE_LIST || control == KUI_NATIVE_TABS ||
           control == KUI_NATIVE_NOTIFICATION || control == KUI_NATIVE_SHEET ||
           control == KUI_NATIVE_GLASS;
}

static int present_action_list(KuiAppRec *app, const char *title, const char *items, int initial) {
    UIViewController *host = kui_root_view_controller(app);
    if (host == nil) return -1;
    NSString *source = items != NULL ? [NSString stringWithUTF8String:items] : @"";
    NSArray<NSString *> *labels = [source componentsSeparatedByString:@"\n"];
    __block int selected = initial;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    UIAlertController *sheet = [UIAlertController alertControllerWithTitle:
        title != NULL ? [NSString stringWithUTF8String:title] : @""
        message:nil preferredStyle:UIAlertControllerStyleActionSheet];
    for (NSInteger index = 0; index < (NSInteger)labels.count; index++) {
        NSString *label = labels[index];
        if (label.length == 0) continue;
        NSInteger captured = index;
        [sheet addAction:[UIAlertAction actionWithTitle:label style:UIAlertActionStyleDefault
            handler:^(__unused UIAlertAction *action) {
                selected = (int)captured;
                dispatch_semaphore_signal(done);
            }]];
    }
    [sheet addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel
        handler:^(__unused UIAlertAction *action) {
            selected = -1;
            dispatch_semaphore_signal(done);
        }]];
    sheet.popoverPresentationController.sourceView = host.view;
    sheet.popoverPresentationController.sourceRect = CGRectMake(host.view.bounds.size.width / 2,
                                                                host.view.bounds.size.height / 2, 1, 1);
    [host presentViewController:sheet animated:YES completion:nil];
    while (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 0)) != 0) {
        [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    }
    return selected;
}

int kui_native_platform_color(KuiAppRec *app, unsigned int initial) {
    (void)app; (void)initial;
    return -1;
}

int kui_native_platform_popup(KuiAppRec *app, const char *items, int x, int y) {
    (void)app; (void)x; (void)y;
    return present_action_list(app, "", items, -1);
}

@interface KuiNotificationDelegate : NSObject <UNUserNotificationCenterDelegate>
@end

@implementation KuiNotificationDelegate
- (void)userNotificationCenter:(UNUserNotificationCenter *)center
       willPresentNotification:(UNNotification *)notification
         withCompletionHandler:(void (^)(UNNotificationPresentationOptions options))completionHandler {
    completionHandler(UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionSound);
}
@end

static KuiNotificationDelegate *g_notification_delegate;

@interface KuiSheetController : UIViewController
@end
@implementation KuiSheetController
- (void)closeSheet {
    [self dismissViewControllerAnimated:YES completion:nil];
}
@end

bool kui_native_platform_sheet(KuiAppRec *app, const char *title, const char *body) {
    UIViewController *host = kui_root_view_controller(app);
    if (host == nil) return false;
    KuiSheetController *sheet = [[KuiSheetController alloc] init];
    sheet.view.backgroundColor = [UIColor systemBackgroundColor];
    UILabel *heading = [[UILabel alloc] initWithFrame:CGRectMake(24, 28, host.view.bounds.size.width - 48, 34)];
    heading.text = title != NULL ? [NSString stringWithUTF8String:title] : @"";
    heading.font = [UIFont systemFontOfSize:24 weight:UIFontWeightBold];
    [sheet.view addSubview:heading];
    UILabel *copy = [[UILabel alloc] initWithFrame:CGRectMake(24, 74, host.view.bounds.size.width - 48, 64)];
    copy.text = body != NULL ? [NSString stringWithUTF8String:body] : @"";
    copy.numberOfLines = 0;
    copy.font = [UIFont systemFontOfSize:15];
    copy.textColor = [UIColor secondaryLabelColor];
    [sheet.view addSubview:copy];
    UIButton *close = [UIButton buttonWithType:UIButtonTypeSystem];
    close.frame = CGRectMake(24, 154, 120, 44);
    [close setTitle:@"Close" forState:UIControlStateNormal];
    close.titleLabel.font = [UIFont systemFontOfSize:16 weight:UIFontWeightSemibold];
    [close addTarget:sheet action:@selector(closeSheet)
              forControlEvents:UIControlEventTouchUpInside];
    [sheet.view addSubview:close];
    sheet.modalPresentationStyle = UIModalPresentationPageSheet;
    if (@available(iOS 15.0, *)) {
        UISheetPresentationController *presentation = sheet.sheetPresentationController;
        if (presentation != nil) {
            presentation.detents = @[UISheetPresentationControllerDetent.mediumDetent,
                                     UISheetPresentationControllerDetent.largeDetent];
            presentation.prefersGrabberVisible = YES;
        }
    }
    [host presentViewController:sheet animated:YES completion:nil];
    return true;
}

bool kui_native_platform_notify(KuiAppRec *app, const char *title, const char *body) {
    (void)app;
    UNUserNotificationCenter *center = [UNUserNotificationCenter currentNotificationCenter];
    if (center == nil) return false;
    if (center.delegate == nil) {
        g_notification_delegate = [KuiNotificationDelegate new];
        center.delegate = g_notification_delegate;
    }
    UNMutableNotificationContent *content = [[UNMutableNotificationContent alloc] init];
    content.title = title != NULL ? [NSString stringWithUTF8String:title] : @"";
    content.body = body != NULL ? [NSString stringWithUTF8String:body] : @"";
    UNNotificationRequest *request = [UNNotificationRequest requestWithIdentifier:[[NSUUID UUID] UUIDString]
        content:content trigger:nil];
    // A first-run notification must wait for the user to grant permission.
    [center requestAuthorizationWithOptions:(UNAuthorizationOptionAlert | UNAuthorizationOptionSound)
        completionHandler:^(BOOL granted, NSError *error) {
            if (error != nil) SDL_Log("kui: notification authorization: %s", error.localizedDescription.UTF8String);
            if (!granted) return;
            [center addNotificationRequest:request withCompletionHandler:^(NSError *failure) {
                if (failure != nil) SDL_Log("kui: notification: %s", failure.localizedDescription.UTF8String);
            }];
        }];
    return true;
}

@interface KuiPickerDelegate : NSObject <UIPickerViewDataSource, UIPickerViewDelegate>
@property(nonatomic, strong) NSArray<NSString *> *labels;
@end

@implementation KuiPickerDelegate
- (NSInteger)numberOfComponentsInPickerView:(__unused UIPickerView *)pickerView {
    return 1;
}
- (NSInteger)pickerView:(__unused UIPickerView *)pickerView numberOfRowsInComponent:(__unused NSInteger)component {
    return (NSInteger)self.labels.count;
}
- (NSString *)pickerView:(__unused UIPickerView *)pickerView titleForRow:(NSInteger)row
             forComponent:(__unused NSInteger)component {
    return row >= 0 && row < (NSInteger)self.labels.count ? self.labels[(NSUInteger)row] : @"";
}
@end

int kui_native_platform_picker(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app;
    UIViewController *host = kui_root_view_controller(app);
    if (host == nil || items == NULL) return -1;
    NSArray<NSString *> *labels = [[NSString stringWithUTF8String:items]
        componentsSeparatedByString:@"\n"];
    if (labels.count == 0) return -1;
    __block int result = -1;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:
        title != NULL ? [NSString stringWithUTF8String:title] : @""
        message:nil preferredStyle:UIAlertControllerStyleAlert];
    KuiPickerDelegate *delegate = [[KuiPickerDelegate alloc] init];
    delegate.labels = labels;
    UIPickerView *picker = [[UIPickerView alloc] initWithFrame:CGRectZero];
    picker.dataSource = delegate;
    picker.delegate = delegate;
    UIViewController *content = [[UIViewController alloc] init];
    content.view.backgroundColor = UIColor.clearColor;
    content.preferredContentSize = CGSizeMake(270.0, 180.0);
    picker.translatesAutoresizingMaskIntoConstraints = NO;
    [content.view addSubview:picker];
    [NSLayoutConstraint activateConstraints:@[
        [picker.leadingAnchor constraintEqualToAnchor:content.view.leadingAnchor],
        [picker.trailingAnchor constraintEqualToAnchor:content.view.trailingAnchor],
        [picker.topAnchor constraintEqualToAnchor:content.view.topAnchor],
        [picker.bottomAnchor constraintEqualToAnchor:content.view.bottomAnchor],
    ]];
    [alert setValue:content forKey:@"contentViewController"];
    NSInteger row = initial >= 0 && initial < (NSInteger)labels.count ? initial : 0;
    [picker selectRow:row inComponent:0 animated:NO];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault
        handler:^(__unused UIAlertAction *action) {
            result = (int)[picker selectedRowInComponent:0];
            dispatch_semaphore_signal(done);
        }]];
    [alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel
        handler:^(__unused UIAlertAction *action) {
            result = -1;
            dispatch_semaphore_signal(done);
        }]];
    [host presentViewController:alert animated:YES completion:nil];
    while (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 0)) != 0) {
        [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    }
    return result;
}

@interface KuiListDelegate : NSObject <UITableViewDataSource, UITableViewDelegate>
@property(nonatomic, strong) NSArray<NSString *> *labels;
@property(nonatomic) NSInteger selected;
@end

@implementation KuiListDelegate
- (NSInteger)tableView:(__unused UITableView *)tableView numberOfRowsInSection:(__unused NSInteger)section {
    return (NSInteger)self.labels.count;
}
- (UITableViewCell *)tableView:(UITableView *)tableView cellForRowAtIndexPath:(NSIndexPath *)indexPath {
    UITableViewCell *cell = [tableView dequeueReusableCellWithIdentifier:@"KestrelListCell"];
    if (cell == nil) {
        cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault
                                     reuseIdentifier:@"KestrelListCell"];
    }
    cell.textLabel.text = self.labels[(NSUInteger)indexPath.row];
    cell.accessoryType = indexPath.row == self.selected ? UITableViewCellAccessoryCheckmark
                                                       : UITableViewCellAccessoryNone;
    return cell;
}
- (void)tableView:(UITableView *)tableView didSelectRowAtIndexPath:(NSIndexPath *)indexPath {
    self.selected = indexPath.row;
    [tableView reloadData];
}
@end

int kui_native_platform_list(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app;
    UIViewController *host = kui_root_view_controller(app);
    if (host == nil || items == NULL) return -1;
    NSArray<NSString *> *labels = [[NSString stringWithUTF8String:items]
        componentsSeparatedByString:@"\n"];
    if (labels.count == 0) return -1;
    __block int result = -1;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:
        title != NULL ? [NSString stringWithUTF8String:title] : @""
        message:nil preferredStyle:UIAlertControllerStyleAlert];
    KuiListDelegate *delegate = [[KuiListDelegate alloc] init];
    delegate.labels = labels;
    delegate.selected = initial >= 0 && initial < (NSInteger)labels.count ? initial : 0;
    UITableView *table = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStyleInsetGrouped];
    table.dataSource = delegate;
    table.delegate = delegate;
    table.backgroundColor = UIColor.clearColor;
    UIViewController *content = [[UIViewController alloc] init];
    content.view.backgroundColor = UIColor.clearColor;
    CGFloat height = MIN(300.0, 56.0 + 44.0 * (CGFloat)labels.count);
    content.preferredContentSize = CGSizeMake(270.0, height);
    table.translatesAutoresizingMaskIntoConstraints = NO;
    [content.view addSubview:table];
    [NSLayoutConstraint activateConstraints:@[
        [table.leadingAnchor constraintEqualToAnchor:content.view.leadingAnchor],
        [table.trailingAnchor constraintEqualToAnchor:content.view.trailingAnchor],
        [table.topAnchor constraintEqualToAnchor:content.view.topAnchor],
        [table.bottomAnchor constraintEqualToAnchor:content.view.bottomAnchor],
    ]];
    [alert setValue:content forKey:@"contentViewController"];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault
        handler:^(__unused UIAlertAction *action) {
            result = (int)delegate.selected;
            dispatch_semaphore_signal(done);
        }]];
    [alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel
        handler:^(__unused UIAlertAction *action) {
            result = -1;
            dispatch_semaphore_signal(done);
        }]];
    [host presentViewController:alert animated:YES completion:nil];
    while (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 0)) != 0) {
        [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    }
    return result;
}

int kui_native_platform_tabs(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app;
    return present_action_list(app, title, items, initial);
}

int kui_native_platform_alert(KuiAppRec *app, const char *title, const char *message,
                              const char *buttons) {
    if (app == NULL) return -1;
    UIViewController *host = kui_root_view_controller(app);
    if (host == nil) return -1;
    __block int selected = -1;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:
        title != NULL ? [NSString stringWithUTF8String:title] : @""
        message:message != NULL ? [NSString stringWithUTF8String:message] : @""
        preferredStyle:UIAlertControllerStyleAlert];
    NSString *source = buttons != NULL ? [NSString stringWithUTF8String:buttons] : @"OK";
    NSArray<NSString *> *labels = [source componentsSeparatedByString:@"|"];
    for (NSInteger index = 0; index < (NSInteger)labels.count; index++) {
        NSString *label = labels[index];
        if (label.length == 0) continue;
        NSInteger captured = index;
        [alert addAction:[UIAlertAction actionWithTitle:label
            style:index == 0 ? UIAlertActionStyleDefault : UIAlertActionStyleCancel
            handler:^(__unused UIAlertAction *action) {
                selected = (int)captured;
                dispatch_semaphore_signal(done);
            }]];
    }
    [host presentViewController:alert animated:YES completion:nil];
    while (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 0)) != 0) {
        [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    }
    return selected;
}

int kui_native_platform_toggle(KuiAppRec *app, const char *title, const char *message, int initial) {
    (void)app;
    UIViewController *host = kui_root_view_controller(app);
    if (host == nil) return -1;
    __block int result = -1;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:
        title != NULL ? [NSString stringWithUTF8String:title] : @""
        message:message != NULL ? [NSString stringWithUTF8String:message] : @""
        preferredStyle:UIAlertControllerStyleAlert];
    UISwitch *toggle = [[UISwitch alloc] initWithFrame:CGRectZero];
    toggle.on = initial != 0;
    UIViewController *content = [[UIViewController alloc] init];
    content.view.backgroundColor = UIColor.clearColor;
    content.preferredContentSize = CGSizeMake(270.0, 52.0);
    toggle.translatesAutoresizingMaskIntoConstraints = NO;
    [content.view addSubview:toggle];
    [NSLayoutConstraint activateConstraints:@[
        [toggle.centerXAnchor constraintEqualToAnchor:content.view.centerXAnchor],
        [toggle.centerYAnchor constraintEqualToAnchor:content.view.centerYAnchor],
    ]];
    [alert setValue:content forKey:@"contentViewController"];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault
        handler:^(__unused UIAlertAction *action) {
            result = toggle.isOn ? 1 : 0;
            dispatch_semaphore_signal(done);
        }]];
    [alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel
        handler:^(__unused UIAlertAction *action) {
            result = -1;
            dispatch_semaphore_signal(done);
        }]];
    [host presentViewController:alert animated:YES completion:nil];
    while (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 0)) != 0) {
        [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    }
    return result;
}


@interface KuiTabBarDelegate : NSObject <UITabBarDelegate>
@property(nonatomic) KuiApp app;
@property(nonatomic, strong) UITabBar *bar;
@end

@implementation KuiTabBarDelegate
- (void)tabBar:(UITabBar *)tabBar didSelectItem:(UITabBarItem *)item {
    if (self.app != 0) kui_app_post(self.app, 1000 + (int)item.tag, NULL);
}
@end

static UIImage *kui_native_tab_icon(NSString *label) {
    NSString *symbol = nil;
    if ([label isEqualToString:@"Home"]) symbol = @"house.fill";
    else if ([label isEqualToString:@"Search"]) symbol = @"magnifyingglass";
    else if ([label isEqualToString:@"Your Library"]) symbol = @"square.stack.fill";
    else if ([label isEqualToString:@"Create"]) symbol = @"plus";
    else if ([label isEqualToString:@"Chats"]) symbol = @"bubble.left.fill";
    else if ([label isEqualToString:@"Calls"]) symbol = @"phone.fill";
    else if ([label isEqualToString:@"You"]) symbol = @"person.fill";
    else if ([label isEqualToString:@"Updates"]) symbol = @"circle.dashed";
    return symbol != nil ? [UIImage systemImageNamed:symbol] : nil;
}

bool kui_native_platform_tabbar_show(KuiAppRec *app, const char *items, int selected) {
    if (app == NULL || items == NULL) return false;
    UIViewController *host = kui_root_view_controller(app);
    if (host == nil) return false;
    NSArray<NSString *> *labels = [[NSString stringWithUTF8String:items]
        componentsSeparatedByString:@"\n"];
    if (labels.count == 0) return false;
    kui_native_platform_tabbar_hide(app);
    UITabBar *bar = [[UITabBar alloc] initWithFrame:CGRectZero];
    bar.translatesAutoresizingMaskIntoConstraints = NO;
    NSMutableArray<UITabBarItem *> *tabItems = [NSMutableArray array];
    for (NSUInteger i = 0; i < labels.count; i++) {
        UIImage *icon = kui_native_tab_icon(labels[i]);
        UITabBarItem *item = [[UITabBarItem alloc] initWithTitle:labels[i] image:icon tag:(NSInteger)i];
        [tabItems addObject:item];
    }
    bar.items = tabItems;
    if (selected >= 0 && (NSUInteger)selected < tabItems.count) {
        bar.selectedItem = tabItems[(NSUInteger)selected];
    }
    KuiTabBarDelegate *delegate = [KuiTabBarDelegate new];
    delegate.bar = bar;
    app->native_tabbar = (__bridge_retained void *)delegate;
    delegate.app = app->handle;
    bar.delegate = delegate;
    [host.view addSubview:bar];
    [NSLayoutConstraint activateConstraints:@[
        [bar.leadingAnchor constraintEqualToAnchor:host.view.leadingAnchor],
        [bar.trailingAnchor constraintEqualToAnchor:host.view.trailingAnchor],
        [bar.bottomAnchor constraintEqualToAnchor:host.view.bottomAnchor],
        [bar.heightAnchor constraintEqualToConstant:49.0 + host.view.safeAreaInsets.bottom],
    ]];
    return true;
}

void kui_native_platform_tabbar_hide(KuiAppRec *app) {
    if (app == NULL || app->native_tabbar == NULL) return;
    KuiTabBarDelegate *delegate = (__bridge_transfer KuiTabBarDelegate *)app->native_tabbar;
    app->native_tabbar = NULL;
    delegate.app = 0;
    delegate.bar.delegate = nil;
    [delegate.bar removeFromSuperview];
    delegate.bar = nil;
}

int kui_native_platform_tabbar_height(KuiAppRec *app) {
    if (app == NULL || app->native_tabbar == NULL) return 0;
    KuiTabBarDelegate *delegate = (__bridge KuiTabBarDelegate *)app->native_tabbar;
    return (int)(49.0 + delegate.bar.superview.safeAreaInsets.bottom);
}

/* Native buttons: each is a UIButton in the root view. It shows an SF Symbol, or its label as the
 * title when the symbol is empty. kui_native_platform_button records the request for this frame.
 * kui_native_platform_sync_buttons runs after layout in kui_frame_end, moves each requested button
 * onto its layout node, and hides the rest. */
@interface KuiNativeButton : NSObject
@property(nonatomic) KuiApp app;
@property(nonatomic) int msg;
@property(nonatomic) int style;
@property(nonatomic) uint32_t tint;
@property(nonatomic) BOOL requested;
@property(nonatomic) BOOL configured;
@property(nonatomic, copy) NSString *symbol;
@property(nonatomic, copy) NSString *title;
@property(nonatomic, strong) UIButton *button;
- (void)tapped;
@end

@implementation KuiNativeButton
- (void)tapped {
    if (self.app != 0) kui_app_post(self.app, self.msg, NULL);
}
@end

static UIColor *kui_native_button_color(uint32_t rgba) {
    return [UIColor colorWithRed:((rgba >> 24) & 0xFF) / 255.0
                           green:((rgba >> 16) & 0xFF) / 255.0
                            blue:((rgba >> 8) & 0xFF) / 255.0
                           alpha:(rgba & 0xFF) / 255.0];
}

static NSMutableDictionary<NSString *, KuiNativeButton *> *kui_native_button_table(KuiAppRec *app, BOOL create) {
    if (app->native_buttons == NULL) {
        if (!create) return nil;
        app->native_buttons = (__bridge_retained void *)[NSMutableDictionary dictionary];
    }
    return (__bridge NSMutableDictionary<NSString *, KuiNativeButton *> *)app->native_buttons;
}

bool kui_native_platform_button(KuiAppRec *app, const char *key, const char *symbol, const char *label,
                                int style, uint32_t tint, int msg) {
#if KUI_UIKIT_HAS_GLASS
    if (@available(iOS 26.0, *)) {
        UIViewController *root = kui_root_view_controller(app);
        if (root == nil || key == NULL || symbol == NULL) return false;
        /* An empty symbol makes a text button: the label becomes its title. */
        BOOL hasGlyph = symbol[0] != '\0';
        NSString *name = [NSString stringWithUTF8String:key];
        NSString *glyph = [NSString stringWithUTF8String:symbol];
        NSString *title = label != NULL ? [NSString stringWithUTF8String:label] : @"";
        if (name == nil || glyph == nil || title == nil) return false;
        if (hasGlyph && [UIImage systemImageNamed:glyph] == nil) return false;
        if (!hasGlyph && title.length == 0) return false;
        NSMutableDictionary<NSString *, KuiNativeButton *> *table = kui_native_button_table(app, YES);
        KuiNativeButton *record = table[name];
        if (record == nil) {
            record = [KuiNativeButton new];
            record.symbol = @"";
            record.button = [UIButton buttonWithType:UIButtonTypeCustom];
            record.button.accessibilityIdentifier = [@"kestrel.native.button." stringByAppendingString:name];
            [record.button addTarget:record action:@selector(tapped) forControlEvents:UIControlEventTouchUpInside];
            [root.view addSubview:record.button];
            table[name] = record;
        }
        record.app = app->handle;
        record.msg = msg;
        record.requested = YES;
        record.button.accessibilityLabel = title.length > 0 ? title : nil;
        if (!record.configured || record.style != style || record.tint != tint
            || ![record.symbol isEqualToString:glyph] || ![record.title isEqualToString:title]) {
            record.configured = YES;
            record.style = style;
            record.tint = tint;
            record.symbol = glyph;
            record.title = title;
            UIButtonConfiguration *configuration = style == 1
                ? [UIButtonConfiguration prominentGlassButtonConfiguration]
                : [UIButtonConfiguration glassButtonConfiguration];
            configuration.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
            if (hasGlyph) {
                configuration.image = [UIImage systemImageNamed:glyph];
                configuration.preferredSymbolConfigurationForImage =
                    [UIImageSymbolConfiguration configurationWithPointSize:20.0 weight:UIImageSymbolWeightSemibold];
            } else {
                configuration.title = title;
            }
            if (style == 1) {
                configuration.baseBackgroundColor = tint != 0 ? kui_native_button_color(tint) : nil;
                configuration.baseForegroundColor = UIColor.whiteColor;
            } else if (!hasGlyph && tint != 0) {
                configuration.baseForegroundColor = kui_native_button_color(tint);
            }
            record.button.configuration = configuration;
        }
        return true;
    }
#endif
    (void)app; (void)key; (void)symbol; (void)label; (void)style; (void)tint; (void)msg;
    return false;
}

void kui_native_platform_sync_buttons(KuiAppRec *app) {
    NSMutableDictionary<NSString *, KuiNativeButton *> *table = kui_native_button_table(app, NO);
    for (NSString *name in table) {
        KuiNativeButton *record = table[name];
        KuiNode node = record.requested ? kui_node_find(record.app, name.UTF8String) : 0;
        BOOL shown = node != 0;
        if (shown) {
            record.button.frame = CGRectMake(kui_node_x(record.app, node), kui_node_y(record.app, node),
                                             kui_node_w(record.app, node), kui_node_h(record.app, node));
        }
        record.requested = NO;
        record.button.hidden = !shown;
    }
}

void kui_native_platform_buttons_clear(KuiAppRec *app) {
    if (app == NULL || app->native_buttons == NULL) return;
    NSMutableDictionary<NSString *, KuiNativeButton *> *table =
        (__bridge_transfer NSMutableDictionary<NSString *, KuiNativeButton *> *)app->native_buttons;
    app->native_buttons = NULL;
    for (NSString *name in table) {
        KuiNativeButton *record = table[name];
        record.app = 0;
        [record.button removeFromSuperview];
        record.button = nil;
    }
    [table removeAllObjects];
}


/* Native date pickers: a UIDatePicker in wheels style, added to the root view. The request is recorded by
 * kui_native_platform_date_picker, which applies the passed value only when it differs from the last one
 * passed. kui_native_platform_sync_date_pickers runs after layout in kui_frame_end, moves each requested
 * picker onto its layout node and hides the rest. */
@interface KuiNativeDatePicker : NSObject
@property(nonatomic) KuiApp app;
@property(nonatomic) int msg;
@property(nonatomic) int mode;
@property(nonatomic) int passedDate;
@property(nonatomic) int passedTime;
@property(nonatomic) BOOL requested;
@property(nonatomic, strong) UIDatePicker *picker;
- (void)changed;
@end

@implementation KuiNativeDatePicker
- (void)changed {
    if (self.app != 0) kui_app_post(self.app, self.msg, NULL);
}
@end

static NSMutableDictionary<NSString *, KuiNativeDatePicker *> *kui_native_date_picker_table(KuiAppRec *app, BOOL create) {
    if (app->native_date_pickers == NULL) {
        if (!create) return nil;
        app->native_date_pickers = (__bridge_retained void *)[NSMutableDictionary dictionary];
    }
    return (__bridge NSMutableDictionary<NSString *, KuiNativeDatePicker *> *)app->native_date_pickers;
}

static KuiNativeDatePicker *kui_native_date_picker_record(KuiAppRec *app, const char *key) {
    NSString *name = key != NULL ? [NSString stringWithUTF8String:key] : nil;
    if (app == NULL || name == nil) return nil;
    return kui_native_date_picker_table(app, NO)[name];
}

/* Every conversion between the engine's yyyymmdd and hhmm integers and an NSDate goes through one
 * Gregorian calendar in the device's time zone, so a value read back is the value that was set. */
static NSCalendar *kui_date_picker_calendar(void) {
    NSCalendar *calendar = [[NSCalendar alloc] initWithCalendarIdentifier:NSCalendarIdentifierGregorian];
    calendar.timeZone = [NSTimeZone localTimeZone];
    return calendar;
}

static NSDate *kui_date_picker_instant(int mode, int date, int time) {
    NSDateComponents *parts = [NSDateComponents new];
    parts.second = 0;
    if (mode == KUI_DATE_PICKER_TIME) {
        parts.year = 2001;
        parts.month = 1;
        parts.day = 1;
    } else {
        parts.year = date / 10000;
        parts.month = (date / 100) % 100;
        parts.day = date % 100;
    }
    if (mode == KUI_DATE_PICKER_DATE) {
        parts.hour = 12; /* noon exists on every local day; some zones skip midnight */
        parts.minute = 0;
    } else {
        parts.hour = time / 100;
        parts.minute = time % 100;
    }
    return [kui_date_picker_calendar() dateFromComponents:parts];
}

bool kui_native_platform_date_picker(KuiAppRec *app, const char *key, int mode, int date, int time, int msg) {
    UIViewController *root = kui_root_view_controller(app);
    NSString *name = key != NULL ? [NSString stringWithUTF8String:key] : nil;
    if (root == nil || name == nil) return false;
    NSMutableDictionary<NSString *, KuiNativeDatePicker *> *table = kui_native_date_picker_table(app, YES);
    KuiNativeDatePicker *record = table[name];
    if (record == nil) {
        record = [KuiNativeDatePicker new];
        record.mode = -1;
        record.passedDate = -1;
        record.passedTime = -1;
        record.picker = [[UIDatePicker alloc] init];
        if (@available(iOS 14.0, *)) record.picker.preferredDatePickerStyle = UIDatePickerStyleWheels;
        record.picker.accessibilityIdentifier = [@"kestrel.native.datepicker." stringByAppendingString:name];
        [record.picker addTarget:record action:@selector(changed) forControlEvents:UIControlEventValueChanged];
        [root.view addSubview:record.picker];
        table[name] = record;
    }
    record.app = app->handle;
    record.msg = msg;
    record.requested = YES;
    if (record.mode != mode) {
        record.mode = mode;
        record.passedDate = -1;
        record.passedTime = -1;
        record.picker.datePickerMode = mode == KUI_DATE_PICKER_DATE ? UIDatePickerModeDate
            : mode == KUI_DATE_PICKER_TIME ? UIDatePickerModeTime : UIDatePickerModeDateAndTime;
    }
    if (date == record.passedDate && time == record.passedTime) return true;

    NSCalendar *calendar = kui_date_picker_calendar();
    NSDate *instant = kui_date_picker_instant(mode, date, time);
    NSDateComponents *shown = [calendar components:NSCalendarUnitYear | NSCalendarUnitMonth | NSCalendarUnitDay |
                                                   NSCalendarUnitHour | NSCalendarUnitMinute fromDate:instant];
    BOOL dayMatches = mode == KUI_DATE_PICKER_TIME ||
                      shown.year * 10000 + shown.month * 100 + shown.day == date;
    BOOL timeMatches = mode == KUI_DATE_PICKER_DATE || shown.hour * 100 + shown.minute == time;
    if (!dayMatches || !timeMatches) {
        SDL_strlcpy(app->native_error, "native date picker: that local time does not exist on that day",
                    sizeof(app->native_error));
        return false;
    }
    record.picker.calendar = calendar;
    record.picker.timeZone = calendar.timeZone;
    record.picker.date = instant;
    record.passedDate = date;
    record.passedTime = time;
    return true;
}

int kui_native_platform_date_value(KuiAppRec *app, const char *key) {
    KuiNativeDatePicker *record = kui_native_date_picker_record(app, key);
    if (record == nil || record.mode == KUI_DATE_PICKER_TIME || record.passedDate < 0) return -1;
    NSDateComponents *parts = [kui_date_picker_calendar() components:NSCalendarUnitYear | NSCalendarUnitMonth |
                                                                     NSCalendarUnitDay fromDate:record.picker.date];
    return (int)(parts.year * 10000 + parts.month * 100 + parts.day);
}

int kui_native_platform_time_value(KuiAppRec *app, const char *key) {
    KuiNativeDatePicker *record = kui_native_date_picker_record(app, key);
    if (record == nil || record.mode == KUI_DATE_PICKER_DATE || record.passedTime < 0) return -1;
    NSDateComponents *parts = [kui_date_picker_calendar() components:NSCalendarUnitHour | NSCalendarUnitMinute
                                                            fromDate:record.picker.date];
    return (int)(parts.hour * 100 + parts.minute);
}

void kui_native_platform_sync_date_pickers(KuiAppRec *app) {
    NSMutableDictionary<NSString *, KuiNativeDatePicker *> *table = kui_native_date_picker_table(app, NO);
    for (NSString *name in table) {
        KuiNativeDatePicker *record = table[name];
        KuiNode node = record.requested ? kui_node_find(record.app, name.UTF8String) : 0;
        BOOL shown = node != 0;
        if (shown) {
            record.picker.frame = CGRectMake(kui_node_x(record.app, node), kui_node_y(record.app, node),
                                             kui_node_w(record.app, node), kui_node_h(record.app, node));
        }
        record.requested = NO;
        record.picker.hidden = !shown;
    }
}

void kui_native_platform_date_pickers_clear(KuiAppRec *app) {
    if (app == NULL || app->native_date_pickers == NULL) return;
    NSMutableDictionary<NSString *, KuiNativeDatePicker *> *table =
        (__bridge_transfer NSMutableDictionary<NSString *, KuiNativeDatePicker *> *)app->native_date_pickers;
    app->native_date_pickers = NULL;
    for (NSString *name in table) {
        KuiNativeDatePicker *record = table[name];
        record.app = 0;
        [record.picker removeFromSuperview];
        record.picker = nil;
    }
    [table removeAllObjects];
}

/* Native switches: a UISwitch added to the root view. kui_native_platform_switch records the request and applies
 * the passed state only when it differs from the state passed last frame. kui_native_platform_sync_switches runs
 * after layout in kui_frame_end, centres each requested switch on its layout node and hides the rest. */
@interface KuiNativeSwitch : NSObject
@property(nonatomic) KuiApp app;
@property(nonatomic) int msg;
@property(nonatomic) int passedOn;
@property(nonatomic) BOOL requested;
@property(nonatomic, strong) UISwitch *toggle;
- (void)changed;
@end

@implementation KuiNativeSwitch
- (void)changed {
    if (self.app != 0) kui_app_post(self.app, self.msg, NULL);
}
@end

static NSMutableDictionary<NSString *, KuiNativeSwitch *> *kui_native_switch_table(KuiAppRec *app, BOOL create) {
    if (app->native_switches == NULL) {
        if (!create) return nil;
        app->native_switches = (__bridge_retained void *)[NSMutableDictionary dictionary];
    }
    return (__bridge NSMutableDictionary<NSString *, KuiNativeSwitch *> *)app->native_switches;
}

bool kui_native_platform_switch(KuiAppRec *app, const char *key, bool on, int msg) {
    UIViewController *root = kui_root_view_controller(app);
    NSString *name = key != NULL ? [NSString stringWithUTF8String:key] : nil;
    if (root == nil || name == nil) return false;
    NSMutableDictionary<NSString *, KuiNativeSwitch *> *table = kui_native_switch_table(app, YES);
    KuiNativeSwitch *record = table[name];
    if (record == nil) {
        record = [KuiNativeSwitch new];
        record.passedOn = -1;
        record.toggle = [[UISwitch alloc] init];
        record.toggle.accessibilityIdentifier = [@"kestrel.native.switch." stringByAppendingString:name];
        [record.toggle addTarget:record action:@selector(changed) forControlEvents:UIControlEventValueChanged];
        [root.view addSubview:record.toggle];
        table[name] = record;
    }
    record.app = app->handle;
    record.msg = msg;
    record.requested = YES;
    if (record.passedOn != (on ? 1 : 0)) {
        record.passedOn = on ? 1 : 0;
        [record.toggle setOn:on animated:NO];
    }
    return true;
}

/* UIKit commits view changes when the run loop next turns, and the frame loop does not turn it every frame.
 * kui_frame_end renders the frame first and calls this after it, so the frame's drawable and these view
 * changes share one Core Animation transaction (see kui_native_platform_present_with_transaction). */
void kui_native_platform_commit(KuiAppRec *app) {
    (void)app;
    [CATransaction flush];
}

static CAMetalLayer *kui_metal_layer_in(CALayer *layer) {
    if ([layer isKindOfClass:[CAMetalLayer class]]) return (CAMetalLayer *)layer;
    for (CALayer *child in layer.sublayers) {
        CAMetalLayer *found = kui_metal_layer_in(child);
        if (found != nil) return found;
    }
    return nil;
}

/* SDL_GPU presents the swapchain through the window's CAMetalLayer. With presentsWithTransaction set, SDL
 * presents each frame after its commit, in the transaction that kui_native_platform_commit flushes. */
void kui_native_platform_present_with_transaction(KuiAppRec *app) {
    if (app == NULL || app->window == NULL) return;
    SDL_PropertiesID properties = SDL_GetWindowProperties(app->window);
    UIWindow *window = (__bridge UIWindow *)SDL_GetPointerProperty(properties,
                                                                   SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    CAMetalLayer *layer = kui_metal_layer_in(window.layer);
    if (layer == nil) {
        SDL_Log("kui: no Metal layer to present with the transaction; native views may trail the frame");
        return;
    }
    /* SDL presents the acquired drawable when its GPU command buffer submits. Transaction-bound present delays visible frames on iOS 27 simulator; ordinary CAMetalLayer presentation flushes each completed frame immediately. */
    layer.presentsWithTransaction = NO;
}

void kui_native_platform_sync_switches(KuiAppRec *app) {
    NSMutableDictionary<NSString *, KuiNativeSwitch *> *table = kui_native_switch_table(app, NO);
    for (NSString *name in table) {
        KuiNativeSwitch *record = table[name];
        KuiNode node = record.requested ? kui_node_find(record.app, name.UTF8String) : 0;
        BOOL shown = node != 0;
        if (shown) {
            record.toggle.center = CGPointMake(kui_node_x(record.app, node) + kui_node_w(record.app, node) / 2.0,
                                               kui_node_y(record.app, node) + kui_node_h(record.app, node) / 2.0);
        }
        record.requested = NO;
        record.toggle.hidden = !shown;
    }
}

void kui_native_platform_switches_clear(KuiAppRec *app) {
    if (app == NULL || app->native_switches == NULL) return;
    NSMutableDictionary<NSString *, KuiNativeSwitch *> *table =
        (__bridge_transfer NSMutableDictionary<NSString *, KuiNativeSwitch *> *)app->native_switches;
    app->native_switches = NULL;
    for (NSString *name in table) {
        KuiNativeSwitch *record = table[name];
        record.app = 0;
        [record.toggle removeFromSuperview];
        record.toggle = nil;
    }
    [table removeAllObjects];
}

@class KuiGlassOverlayView;

@interface KuiGlassChipView : UIVisualEffectView
@property(nonatomic, strong) KuiGlassOverlayView *overlay;
@property(nonatomic) KuiAppRec *app;
@property(nonatomic) int selection;
- (void)tapped;
@end

@interface KuiGlassOverlayView : UIView
@property(nonatomic, strong) UIVisualEffectView *glass;
- (void)dismiss;
@end

@implementation KuiGlassChipView
- (void)tapped {
    if (self.app != NULL) self.app->native_glass_selection = self.selection;
    [self.overlay dismiss];
}
@end

@implementation KuiGlassOverlayView
- (void)dismiss {
    [UIView animateWithDuration:0.18 animations:^{
        self.alpha = 0.0;
    } completion:^(__unused BOOL finished) {
        [self removeFromSuperview];
    }];
}
- (void)tappedOutside:(UITapGestureRecognizer *)recognizer {
    CGPoint point = [recognizer locationInView:self];
    if (!CGRectContainsPoint(self.glass.frame, point)) [self dismiss];
}
@end

static NSString *kui_glass_text(const char *value) {
    return value != NULL ? [NSString stringWithUTF8String:value] : @"";
}

bool kui_native_platform_glass_styled(KuiAppRec *app, const char *title, const char *body,
                                      int style, uint32_t tint, double corner_radius, bool interactive) {
#if KUI_UIKIT_HAS_GLASS
    if (@available(iOS 26.0, *)) {
        UIViewController *root = kui_root_view_controller(app);
        if (root.view == nil) return false;

        KuiGlassOverlayView *overlay = [[KuiGlassOverlayView alloc] initWithFrame:root.view.bounds];
        overlay.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        overlay.backgroundColor = UIColor.clearColor;
        overlay.accessibilityViewIsModal = YES;
        overlay.accessibilityIdentifier = @"kestrel.native.glass";

        UIGlassEffectStyle glassStyle = style == 1 ? UIGlassEffectStyleClear : UIGlassEffectStyleRegular;
        UIGlassEffect *effect = [UIGlassEffect effectWithStyle:glassStyle];
        effect.interactive = interactive;
        if (tint != 0) {
            effect.tintColor = [UIColor colorWithRed:((tint >> 16) & 0xFF) / 255.0
                                               green:((tint >> 8) & 0xFF) / 255.0
                                                blue:(tint & 0xFF) / 255.0
                                               alpha:((tint >> 24) & 0xFF) / 255.0];
        }
        UIVisualEffectView *glass = [[UIVisualEffectView alloc] initWithEffect:effect];
        glass.translatesAutoresizingMaskIntoConstraints = NO;
        glass.layer.cornerRadius = corner_radius > 0.0 ? (CGFloat)corner_radius : 28.0;
        glass.layer.cornerCurve = kCACornerCurveContinuous;
        glass.clipsToBounds = YES;
        overlay.glass = glass;

        UILabel *heading = [[UILabel alloc] init];
        heading.translatesAutoresizingMaskIntoConstraints = NO;
        heading.text = kui_glass_text(title);
        heading.font = [UIFont preferredFontForTextStyle:UIFontTextStyleTitle2];
        heading.textColor = UIColor.labelColor;
        heading.numberOfLines = 0;
        heading.accessibilityIdentifier = @"kestrel.native.glass.title";

        UILabel *detail = [[UILabel alloc] init];
        detail.translatesAutoresizingMaskIntoConstraints = NO;
        detail.text = kui_glass_text(body);
        detail.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody];
        detail.textColor = UIColor.secondaryLabelColor;
        detail.numberOfLines = 0;
        detail.accessibilityIdentifier = @"kestrel.native.glass.body";

        UIButtonConfiguration *configuration = [UIButtonConfiguration filledButtonConfiguration];
        configuration.title = @"Dismiss";
        configuration.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
        UIButton *button = [UIButton buttonWithConfiguration:configuration primaryAction:nil];
        button.translatesAutoresizingMaskIntoConstraints = NO;
        button.accessibilityIdentifier = @"kestrel.native.glass.dismiss";
        [button addTarget:overlay action:@selector(dismiss) forControlEvents:UIControlEventTouchUpInside];

        [glass.contentView addSubview:heading];
        [glass.contentView addSubview:detail];
        [glass.contentView addSubview:button];
        [overlay addSubview:glass];
        UITapGestureRecognizer *tap = [[UITapGestureRecognizer alloc] initWithTarget:overlay action:@selector(tappedOutside:)];
        [overlay addGestureRecognizer:tap];
        [root.view addSubview:overlay];

        [NSLayoutConstraint activateConstraints:@[
            [glass.centerXAnchor constraintEqualToAnchor:overlay.centerXAnchor],
            [glass.centerYAnchor constraintEqualToAnchor:overlay.centerYAnchor],
            [glass.leadingAnchor constraintGreaterThanOrEqualToAnchor:overlay.leadingAnchor constant:24.0],
            [glass.widthAnchor constraintLessThanOrEqualToConstant:360.0],
            [heading.topAnchor constraintEqualToAnchor:glass.contentView.topAnchor constant:24.0],
            [heading.leadingAnchor constraintEqualToAnchor:glass.contentView.leadingAnchor constant:24.0],
            [heading.trailingAnchor constraintEqualToAnchor:glass.contentView.trailingAnchor constant:-24.0],
            [detail.topAnchor constraintEqualToAnchor:heading.bottomAnchor constant:8.0],
            [detail.leadingAnchor constraintEqualToAnchor:heading.leadingAnchor],
            [detail.trailingAnchor constraintEqualToAnchor:heading.trailingAnchor],
            [button.topAnchor constraintEqualToAnchor:detail.bottomAnchor constant:20.0],
            [button.leadingAnchor constraintEqualToAnchor:heading.leadingAnchor],
            [button.bottomAnchor constraintEqualToAnchor:glass.contentView.bottomAnchor constant:-24.0],
        ]];

        overlay.alpha = 0.0;
        [UIView animateWithDuration:0.22 animations:^{ overlay.alpha = 1.0; }];
        UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, heading);
        return true;
    }
#endif
    (void)app; (void)title; (void)body; (void)style; (void)tint;
    (void)corner_radius; (void)interactive;
    return false;
}

bool kui_native_platform_glass(KuiAppRec *app, const char *title, const char *body) {
    return kui_native_platform_glass_styled(app, title, body, 0, 0, 28.0, true);
}

bool kui_native_platform_window_material(KuiAppRec *app, int material) {
    (void)app; (void)material; return false;
}

bool kui_native_platform_glass_cluster(KuiAppRec *app, const char *first, const char *second,
                                       int style, uint32_t tint, double corner_radius, double spacing) {
#if KUI_UIKIT_HAS_GLASS
    if (@available(iOS 26.0, *)) {
        UIViewController *root = kui_root_view_controller(app);
        if (root.view == nil) return false;

        KuiGlassOverlayView *overlay = [[KuiGlassOverlayView alloc] initWithFrame:root.view.bounds];
        overlay.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        overlay.backgroundColor = UIColor.clearColor;
        overlay.accessibilityViewIsModal = YES;
        overlay.accessibilityIdentifier = @"kestrel.native.glass.cluster";

        UIGlassContainerEffect *containerEffect = [UIGlassContainerEffect new];
        containerEffect.spacing = spacing > 0.0 ? (CGFloat)spacing : 12.0;
        UIVisualEffectView *container = [[UIVisualEffectView alloc] initWithEffect:containerEffect];
        container.translatesAutoresizingMaskIntoConstraints = NO;
        overlay.glass = container;

        UIGlassEffectStyle glassStyle = style == 1 ? UIGlassEffectStyleClear : UIGlassEffectStyleRegular;
        NSArray<NSString *> *labels = @[kui_glass_text(first), kui_glass_text(second)];
        NSMutableArray<UIVisualEffectView *> *chips = [NSMutableArray array];
        for (NSUInteger index = 0; index < labels.count; index++) {
            UIGlassEffect *effect = [UIGlassEffect effectWithStyle:glassStyle];
            effect.interactive = YES;
            if (tint != 0) {
                effect.tintColor = [UIColor colorWithRed:((tint >> 16) & 0xFF) / 255.0
                                                   green:((tint >> 8) & 0xFF) / 255.0
                                                    blue:(tint & 0xFF) / 255.0
                                                   alpha:((tint >> 24) & 0xFF) / 255.0];
            }
            KuiGlassChipView *chip = [[KuiGlassChipView alloc] initWithEffect:effect];
            chip.overlay = overlay;
            chip.app = app;
            chip.selection = (int)index;
            chip.translatesAutoresizingMaskIntoConstraints = NO;
            chip.layer.cornerRadius = corner_radius > 0.0 ? (CGFloat)corner_radius : 24.0;
            chip.layer.cornerCurve = kCACornerCurveContinuous;
            chip.clipsToBounds = YES;
            UILabel *label = [[UILabel alloc] init];
            label.translatesAutoresizingMaskIntoConstraints = NO;
            label.text = labels[index];
            label.font = [UIFont preferredFontForTextStyle:UIFontTextStyleHeadline];
            label.textColor = UIColor.labelColor;
            label.accessibilityIdentifier = index == 0
                ? @"kestrel.native.glass.cluster.first"
                : @"kestrel.native.glass.cluster.second";
            [chip.contentView addSubview:label];
            [chip addGestureRecognizer:[[UITapGestureRecognizer alloc] initWithTarget:chip
                                                                               action:@selector(tapped)]];
            [NSLayoutConstraint activateConstraints:@[
                [label.centerXAnchor constraintEqualToAnchor:chip.contentView.centerXAnchor],
                [label.centerYAnchor constraintEqualToAnchor:chip.contentView.centerYAnchor],
            ]];
            [chips addObject:chip];
        }

        [container.contentView addSubview:chips[0]];
        [container.contentView addSubview:chips[1]];
        [NSLayoutConstraint activateConstraints:@[
            [chips[0].leadingAnchor constraintEqualToAnchor:container.contentView.leadingAnchor constant:12.0],
            [chips[0].topAnchor constraintEqualToAnchor:container.contentView.topAnchor constant:12.0],
            [chips[0].bottomAnchor constraintEqualToAnchor:container.contentView.bottomAnchor constant:-12.0],
            [chips[0].heightAnchor constraintEqualToConstant:56.0],
            [chips[1].leadingAnchor constraintEqualToAnchor:chips[0].trailingAnchor constant:12.0],
            [chips[1].trailingAnchor constraintEqualToAnchor:container.contentView.trailingAnchor constant:-12.0],
            [chips[1].topAnchor constraintEqualToAnchor:chips[0].topAnchor],
            [chips[1].bottomAnchor constraintEqualToAnchor:chips[0].bottomAnchor],
            [chips[1].widthAnchor constraintEqualToAnchor:chips[0].widthAnchor],
        ]];

        [overlay addSubview:container];
        UITapGestureRecognizer *tap = [[UITapGestureRecognizer alloc] initWithTarget:overlay action:@selector(tappedOutside:)];
        [overlay addGestureRecognizer:tap];
        [root.view addSubview:overlay];
        NSLayoutConstraint *fitWidth = [container.widthAnchor constraintEqualToAnchor:overlay.widthAnchor
                                                                        constant:-48.0];
        fitWidth.priority = 999.0;
        [NSLayoutConstraint activateConstraints:@[
            [container.centerXAnchor constraintEqualToAnchor:overlay.centerXAnchor],
            [container.centerYAnchor constraintEqualToAnchor:overlay.centerYAnchor],
            fitWidth,
            [container.widthAnchor constraintLessThanOrEqualToConstant:300.0],
            [container.heightAnchor constraintEqualToConstant:80.0],
        ]];
        overlay.alpha = 0.0;
        [UIView animateWithDuration:0.22 animations:^{ overlay.alpha = 1.0; }];
        UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, chips[0]);
        return true;
    }
#endif
    (void)app; (void)first; (void)second; (void)style; (void)tint;
    (void)corner_radius; (void)spacing;
    return false;
}
