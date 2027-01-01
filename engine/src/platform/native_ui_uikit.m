#import <UIKit/UIKit.h>
#import <QuartzCore/CAMetalLayer.h>
#import <objc/runtime.h>
#if __has_include(<UIKit/UIGlassEffect.h>)
#import <UIKit/UIGlassEffect.h>
#define KUI_UIKIT_HAS_GLASS 1
#else
#define KUI_UIKIT_HAS_GLASS 0
#endif
#include "../internal.h"
#include "words_apple.h"

void kui_uikit_mirror(bool on) {
    UIView.appearance.semanticContentAttribute = on ? UISemanticContentAttributeForceRightToLeft
                                                    : UISemanticContentAttributeUnspecified;
}

/* SDL types into a hidden text field below the root view. */
void kui_uikit_keyboard(SDL_Window *window, int kind) {
    UIWindow *shown = (__bridge UIWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    UITextField *field = nil;
    for (UIView *view in shown.rootViewController.view.subviews)
        if ([view isKindOfClass:UITextField.class] && view.isFirstResponder) field = (UITextField *)view;
    if (field == nil) return;
    if (kind == KUI_INPUT_PHONE) {
        field.keyboardType = UIKeyboardTypePhonePad;
        field.textContentType = UITextContentTypeTelephoneNumber;
    } else if (kind == KUI_INPUT_URL) {
        field.keyboardType = UIKeyboardTypeURL;
        field.textContentType = UITextContentTypeURL;
    } else if (kind == KUI_INPUT_CARD_NUMBER) {
        field.keyboardType = UIKeyboardTypeNumberPad;
        field.textContentType = UITextContentTypeCreditCardNumber;
    } else if (kind == KUI_INPUT_NEW_PASSWORD) {
        field.textContentType = UITextContentTypeNewPassword;
    }
    field.returnKeyType = kind == KUI_INPUT_SEARCH ? UIReturnKeySearch : UIReturnKeyDefault;
    [field reloadInputViews];
}

/* A view that iOS keeps at the upper edge of the keyboard, also while that slides or a finger pulls it down. What is on
 * the screen of it says where the keyboard is drawn. */
static UIView *keyboard_edge;
static double keyboard_rests; /* when its slide ends, on CACurrentMediaTime's clock */

/* Lets a finger that pulls a list down take the keyboard along, as in the lists of iOS. Only a scroll view of the system
 * can do that, so an empty one follows the finger beside the engine, which scrolls the list itself. */
@interface KuiKeyboardPull : UIScrollView
@property(nonatomic) KuiApp handle;
@end

@implementation KuiKeyboardPull
- (BOOL)gestureRecognizer:(UIGestureRecognizer *)gesture shouldReceiveTouch:(UITouch *)touch {
    KuiAppRec *app = kui_internal_app(self.handle);
    /* A touch on the field itself scrolls or selects its text. */
    if (app == NULL || gesture != self.panGestureRecognizer || touch.view != self.superview || app->keyboard <= 0.0 ||
        !kui_uikit_text_pulls(app)) return NO;
    CGPoint at = [touch locationInView:self.superview];
    for (int i = kui_hit_test(app, at.x, at.y); i >= 0 && i < app->node_count; i = app->nodes[i].parent) {
        if (app->nodes[i].kind != KUI_SCROLL) continue;
        double across = 0.0, down = 0.0;
        kui_scroll_ranges(app, i, &across, &down);
        if (across > 0.0 && down <= 0.0) continue;
        self.contentOffset = CGPointMake(0.0, self.bounds.size.height);
        return YES;
    }
    return NO;
}
@end

static void pull_keyboard(KuiAppRec *app, UIView *root) {
    static KuiKeyboardPull *pull;
    if (pull == nil) {
        pull = [KuiKeyboardPull new];
        pull.keyboardDismissMode = UIScrollViewKeyboardDismissModeInteractive;
        pull.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
        pull.userInteractionEnabled = NO;
        pull.scrollsToTop = NO;
        pull.showsVerticalScrollIndicator = pull.showsHorizontalScrollIndicator = NO;
        pull.accessibilityElementsHidden = YES;
        pull.panGestureRecognizer.cancelsTouchesInView = NO;
        pull.panGestureRecognizer.delaysTouchesBegan = pull.panGestureRecognizer.delaysTouchesEnded = NO;
    }
    pull.handle = app->handle;
    if (pull.superview != root) {
        [root insertSubview:pull atIndex:0];
        [root addGestureRecognizer:pull.panGestureRecognizer];
    }
    if (!CGRectEqualToRect(pull.frame, root.bounds)) {
        pull.frame = root.bounds;
        pull.contentSize = CGSizeMake(root.bounds.size.width, 3.0 * root.bounds.size.height);
    }
}

static void watch_keyboard(KuiAppRec *app, UIView *root) {
    pull_keyboard(app, root);
    if (keyboard_edge != nil && keyboard_edge.superview == root) return;
    [keyboard_edge removeFromSuperview];
    keyboard_edge = [UIView new];
    keyboard_edge.userInteractionEnabled = NO;
    keyboard_edge.translatesAutoresizingMaskIntoConstraints = NO;
    [root insertSubview:keyboard_edge atIndex:0];
    if (@available(iOS 17.0, *)) root.keyboardLayoutGuide.usesBottomSafeArea = NO;
    [NSLayoutConstraint activateConstraints:@[
        [keyboard_edge.bottomAnchor constraintEqualToAnchor:root.keyboardLayoutGuide.topAnchor],
        [keyboard_edge.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
        [keyboard_edge.widthAnchor constraintEqualToConstant:1.0],
        [keyboard_edge.heightAnchor constraintEqualToConstant:1.0],
    ]];
    static bool watches;
    if (watches) return;
    watches = true;
    KuiApp handle = app->handle;
    [NSNotificationCenter.defaultCenter addObserverForName:UIKeyboardWillChangeFrameNotification object:nil
        queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
            double ms = [note.userInfo[UIKeyboardAnimationDurationUserInfoKey] doubleValue];
            keyboard_rests = CACurrentMediaTime() + ms + 0.15;
            kui_wake(handle);
        }];
    for (NSNotificationName name in @[UIKeyboardDidShowNotification, UIKeyboardDidHideNotification])
        [NSNotificationCenter.defaultCenter addObserverForName:name object:nil queue:NSOperationQueue.mainQueue
            usingBlock:^(NSNotification *note) {
                (void)note;
                keyboard_rests = CACurrentMediaTime() + 0.05;
                kui_wake(handle);
            }];
}

/* The layer of `keyboard_edge` as it will be when the next frame is on the screen. The system moves the keyboard at the
 * very last moment, and a frame takes longer to get there: without this the page trails behind. */
static CALayer *keyboard_ahead(void) {
    static CALayer *ahead;
    static CAAnimation *followed;
    CALayer *edge = keyboard_edge.layer;
    CAAnimation *slide = [edge animationForKey:@"position"];
    double lead = kui_uikit_frame_shown_time() - CACurrentMediaTime();
    if (slide == nil || slide.beginTime <= 0.0 || lead <= 0.0) return nil;
    if (ahead == nil) {
        ahead = [CALayer new];
        ahead.hidden = YES;
    }
    if (ahead.superlayer != edge.superlayer) [edge.superlayer addSublayer:ahead];
    if (followed != slide) {
        followed = slide;
        [CATransaction begin];
        CATransaction.disableActions = YES;
        ahead.bounds = edge.bounds;
        ahead.position = edge.position;
        CAAnimation *early = [slide copy];
        early.delegate = nil;
        early.beginTime = slide.beginTime - fmin(lead, 0.05);
        early.fillMode = kCAFillModeBoth;
        early.removedOnCompletion = NO;
        [ahead addAnimation:early forKey:@"position"];
        [CATransaction commit];
    }
    return ahead.presentationLayer;
}

double kui_uikit_keyboard_height(KuiAppRec *app) {
    UIWindow *window = (__bridge UIWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    UIView *root = window.rootViewController.view;
    if (root == nil) return 0.0;
    watch_keyboard(app, root);
    CALayer *shown = keyboard_ahead() ?: keyboard_edge.layer.presentationLayer;
    if (shown == nil || keyboard_edge.frame.origin.y <= 0.0) return 0.0;
    /* SDL may have moved the root, and the keyboard did not move with it. */
    double over = window.bounds.size.height - CGRectGetMaxY(shown.frame) - root.frame.origin.y;
    return over > 1.0 ? over : 0.0;
}

bool kui_uikit_keyboard_moves(void) { return CACurrentMediaTime() < keyboard_rests; }

static UIViewController *kui_root_view_controller(KuiAppRec *app) {
    if (app == NULL || app->window == NULL) return nil;
    UIWindow *window = (__bridge UIWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    UIViewController *controller = window.rootViewController;
    while (controller.presentedViewController != nil) controller = controller.presentedViewController;
    return controller;
}

/* The controller of the app itself, which the controls over the page belong to, also under an open alert. */
static UIViewController *kui_page_controller(KuiAppRec *app) {
    UIViewController *top = kui_root_view_controller(app);
    return top != nil ? top.viewIfLoaded.window.rootViewController ?: top : nil;
}

/* The generators stay, and each is readied for its next use. A new one answers late, since it wakes the motor first. */
bool kui_native_platform_haptic(KuiAppRec *app, int style) {
    (void)app;
    if (style == KUI_HAPTIC_SELECTION) {
        static UISelectionFeedbackGenerator *selection;
        if (selection == nil) selection = [UISelectionFeedbackGenerator new];
        [selection selectionChanged];
        [selection prepare];
        return true;
    }
    if (style == KUI_HAPTIC_SUCCESS || style == KUI_HAPTIC_WARNING || style == KUI_HAPTIC_ERROR) {
        static UINotificationFeedbackGenerator *result;
        if (result == nil) result = [UINotificationFeedbackGenerator new];
        [result notificationOccurred:style == KUI_HAPTIC_WARNING ? UINotificationFeedbackTypeWarning
                                   : style == KUI_HAPTIC_ERROR   ? UINotificationFeedbackTypeError
                                                                 : UINotificationFeedbackTypeSuccess];
        [result prepare];
        return true;
    }
    UIImpactFeedbackStyle feedback = style == KUI_HAPTIC_MEDIUM ? UIImpactFeedbackStyleMedium
                                   : style == KUI_HAPTIC_HEAVY  ? UIImpactFeedbackStyleHeavy
                                   : style == KUI_HAPTIC_SOFT   ? UIImpactFeedbackStyleSoft
                                   : style == KUI_HAPTIC_RIGID  ? UIImpactFeedbackStyleRigid
                                                                : UIImpactFeedbackStyleLight;
    static UIImpactFeedbackGenerator *impacts[UIImpactFeedbackStyleRigid + 1];
    if (impacts[feedback] == nil) impacts[feedback] = [[UIImpactFeedbackGenerator alloc] initWithStyle:feedback];
    [impacts[feedback] impactOccurred];
    [impacts[feedback] prepare];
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
    if (control == KUI_NATIVE_SWITCH || control == KUI_NATIVE_QUESTION) return YES;
    if (control == KUI_NATIVE_MENU) {
        if (@available(iOS 17.4, *)) return YES;
        return NO;
    }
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
    [sheet addAction:[UIAlertAction actionWithTitle:kui_said(@"Cancel", nil) style:UIAlertActionStyleCancel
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
    [close setTitle:kui_said(@"Close", nil) forState:UIControlStateNormal];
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
    [alert addAction:[UIAlertAction actionWithTitle:kui_said(@"OK", nil) style:UIAlertActionStyleDefault
        handler:^(__unused UIAlertAction *action) {
            result = (int)[picker selectedRowInComponent:0];
            dispatch_semaphore_signal(done);
        }]];
    [alert addAction:[UIAlertAction actionWithTitle:kui_said(@"Cancel", nil) style:UIAlertActionStyleCancel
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
    [alert addAction:[UIAlertAction actionWithTitle:kui_said(@"OK", nil) style:UIAlertActionStyleDefault
        handler:^(__unused UIAlertAction *action) {
            result = (int)delegate.selected;
            dispatch_semaphore_signal(done);
        }]];
    [alert addAction:[UIAlertAction actionWithTitle:kui_said(@"Cancel", nil) style:UIAlertActionStyleCancel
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
    NSInteger last = (NSInteger)labels.count - 1;
    for (NSInteger index = 0; index < (NSInteger)labels.count; index++) {
        NSString *label = labels[index];
        if (label.length == 0) continue;
        NSInteger captured = index;
        [alert addAction:[UIAlertAction actionWithTitle:label
            /* An alert takes one button of the cancel kind, and another one raises. */
            style:index > 0 && index == last ? UIAlertActionStyleCancel : UIAlertActionStyleDefault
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
    [alert addAction:[UIAlertAction actionWithTitle:kui_said(@"OK", nil) style:UIAlertActionStyleDefault
        handler:^(__unused UIAlertAction *action) {
            result = toggle.isOn ? 1 : 0;
            dispatch_semaphore_signal(done);
        }]];
    [alert addAction:[UIAlertAction actionWithTitle:kui_said(@"Cancel", nil) style:UIAlertActionStyleCancel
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

/* Native buttons: each is a UIButton in the root view. It shows an SF Symbol, or its label as the title when the
 * symbol is empty. A group is a capsule of glass with a button for each symbol, and a node with only a menu has a
 * button that nobody sees. kui_native_platform_sync_buttons runs after layout in kui_frame_end, moves each one that
 * the frame asked for onto its layout node, and lets the rest fade out. */
@interface KuiNativeButton : NSObject
@property(nonatomic) KuiApp app;
@property(nonatomic) int msg;
@property(nonatomic) int step;
@property(nonatomic) BOOL requested, shown;
@property(nonatomic, copy) NSString *look; /* what the button was made from */
@property(nonatomic, copy) NSString *entries; /* what the menu was made from */
@property(nonatomic, strong) NSArray<NSNumber *> *messages; /* of the menu, for this frame */
@property(nonatomic, strong) UIView *view; /* the button, or the glass around those of a group */
@property(nonatomic, strong) UIButton *button;
@property(nonatomic, strong) NSArray<UIButton *> *group;
@property(nonatomic, strong) UIMenu *menu;
@property(nonatomic) BOOL menuRequested, held; /* held: the menu opens when a finger rests on the node */
- (void)tapped:(UIButton *)sender;
@end

@implementation KuiNativeButton
- (void)tapped:(UIButton *)sender {
    if (self.app == 0 || self.msg <= 0) return;
    kui_app_post_press(self.app, self.msg + (self.group != nil ? (int)sender.tag * self.step : 0));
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

static KuiNativeButton *native_button_record(KuiAppRec *app, const char *key) {
    NSString *name = key != NULL ? [NSString stringWithUTF8String:key] : nil;
    if (name.length == 0) return nil;
    NSMutableDictionary<NSString *, KuiNativeButton *> *table = kui_native_button_table(app, YES);
    KuiNativeButton *record = table[name];
    if (record == nil) {
        record = [KuiNativeButton new];
        table[name] = record;
    }
    record.app = app->handle;
    return record;
}

static void native_button_put(KuiNativeButton *record, UIView *root, const char *key, UIView *view) {
    [record.view removeFromSuperview];
    record.view = view;
    record.shown = NO;
    view.hidden = YES;
    view.alpha = 0.0;
    view.accessibilityIdentifier = [@"kestrel.native.button." stringByAppendingString:[NSString stringWithUTF8String:key]];
    [root addSubview:view];
}

/* The symbols of a bar, as large as UIKit draws them there. */
static UIImageSymbolConfiguration *bar_symbol(void) {
    return [UIImageSymbolConfiguration configurationWithPointSize:17.0 weight:UIImageSymbolWeightMedium
                                                            scale:UIImageSymbolScaleLarge];
}

bool kui_native_platform_button(KuiAppRec *app, const char *key, const char *symbol, const char *label,
                                int style, uint32_t tint, int msg) {
#if KUI_UIKIT_HAS_GLASS
    if (@available(iOS 26.0, *)) {
        UIViewController *root = kui_page_controller(app);
        if (root == nil || key == NULL || symbol == NULL) return false;
        /* An empty symbol makes a text button: the label becomes its title. */
        BOOL hasGlyph = symbol[0] != '\0';
        NSString *glyph = [NSString stringWithUTF8String:symbol];
        NSString *title = label != NULL ? [NSString stringWithUTF8String:label] : @"";
        if (glyph == nil || title == nil) return false;
        if (hasGlyph && [UIImage systemImageNamed:glyph] == nil) return false;
        if (!hasGlyph && title.length == 0) return false;
        KuiNativeButton *record = native_button_record(app, key);
        if (record == nil) return false;
        NSString *look = [NSString stringWithFormat:@"%d\x1f%u\x1f%@\x1f%@", style, tint, glyph, title];
        if (![record.look isEqualToString:look]) {
            if (record.button == nil || record.look == nil) {
                record.button = [UIButton buttonWithType:UIButtonTypeCustom];
                [record.button addTarget:record action:@selector(tapped:) forControlEvents:UIControlEventTouchUpInside];
                record.group = nil;
                record.entries = nil;
                native_button_put(record, root.view, key, record.button);
            }
            record.look = look;
            record.button.accessibilityLabel = title.length > 0 ? title : nil;
            UIButtonConfiguration *configuration = style == 1
                ? [UIButtonConfiguration prominentGlassButtonConfiguration]
                : [UIButtonConfiguration glassButtonConfiguration];
            configuration.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
            if (hasGlyph) {
                UIImage *image = [UIImage systemImageNamed:glyph withConfiguration:bar_symbol()];
                /* Glass draws a symbol in its own colour, unless the symbol brings one. */
                if (style != 1 && tint != 0)
                    image = [image imageWithTintColor:kui_native_button_color(tint) renderingMode:UIImageRenderingModeAlwaysOriginal];
                configuration.image = image;
                configuration.contentInsets = NSDirectionalEdgeInsetsZero;
            } else {
                /* Style 2 is the button that confirms, which iOS sets bolder than the others. */
                UIFont *font = [UIFont systemFontOfSize:17.0 weight:style == 0 ? UIFontWeightRegular : UIFontWeightSemibold];
                configuration.attributedTitle = [[NSAttributedString alloc] initWithString:title
                                                                                attributes:@{NSFontAttributeName: font}];
                configuration.titleLineBreakMode = NSLineBreakByTruncatingTail;
                configuration.contentInsets = NSDirectionalEdgeInsetsMake(0.0, 8.0, 0.0, 8.0);
            }
            if (style == 1) {
                configuration.baseBackgroundColor = tint != 0 ? kui_native_button_color(tint) : nil;
                configuration.baseForegroundColor = UIColor.whiteColor;
            } else if (tint != 0) {
                configuration.baseForegroundColor = kui_native_button_color(tint);
            }
            record.button.configuration = configuration;
        }
        record.msg = msg;
        record.requested = YES;
        return true;
    }
#endif
    (void)app; (void)key; (void)symbol; (void)label; (void)style; (void)tint; (void)msg;
    return false;
}

bool kui_native_platform_button_group(KuiAppRec *app, const char *key, const char *symbols, const char *labels,
                                      uint32_t tint, int first_msg, int step) {
#if KUI_UIKIT_HAS_GLASS
    if (@available(iOS 26.0, *)) {
        UIViewController *root = kui_page_controller(app);
        NSArray<NSString *> *names = [[NSString stringWithUTF8String:symbols] componentsSeparatedByString:@"\n"];
        NSArray<NSString *> *titles = [[NSString stringWithUTF8String:labels] componentsSeparatedByString:@"\n"];
        if (root == nil || names.count == 0 || names.count > 8 || names.count != titles.count) return false;
        NSMutableArray<UIImage *> *images = [NSMutableArray array];
        for (NSUInteger i = 0; i < names.count; i++) {
            NSString *symbol = [names[i] hasSuffix:@"|menu"] ? [names[i] substringToIndex:names[i].length - 5] : names[i];
            UIImage *image = [UIImage systemImageNamed:symbol withConfiguration:bar_symbol()];
            if (image == nil || titles[i].length == 0) return false;
            [images addObject:image];
        }
        KuiNativeButton *record = native_button_record(app, key);
        if (record == nil) return false;
        if (record.group.count != names.count) {
            UIGlassEffect *glass = [UIGlassEffect effectWithStyle:UIGlassEffectStyleRegular];
            glass.interactive = YES;
            UIVisualEffectView *surface = [[UIVisualEffectView alloc] initWithEffect:glass];
            surface.cornerConfiguration = [UICornerConfiguration capsuleConfiguration];
            NSMutableArray<UIButton *> *group = [NSMutableArray array];
            for (NSUInteger i = 0; i < names.count; i++) {
                UIButton *button = [UIButton buttonWithType:UIButtonTypeSystem];
                button.tag = (NSInteger)i;
                [button addTarget:record action:@selector(tapped:) forControlEvents:UIControlEventTouchUpInside];
                [group addObject:button];
            }
            UIStackView *row = [[UIStackView alloc] initWithArrangedSubviews:group];
            row.distribution = UIStackViewDistributionFillEqually;
            row.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
            [surface.contentView addSubview:row];
            record.button = nil;
            record.group = group;
            record.look = nil;
            native_button_put(record, root.view, key, surface);
        }
        NSString *look = [NSString stringWithFormat:@"%u\x1f%s\x1f%s", tint, symbols, labels];
        if (![record.look isEqualToString:look]) {
            record.look = look;
            for (NSUInteger i = 0; i < names.count; i++) {
                [record.group[i] setImage:images[i] forState:UIControlStateNormal];
                record.group[i].accessibilityLabel = titles[i];
                record.group[i].tintColor = tint != 0 ? kui_native_button_color(tint) : nil;
            }
        }
        record.msg = first_msg;
        record.step = step;
        record.requested = YES;
        return true;
    }
#endif
    (void)app; (void)key; (void)symbols; (void)labels; (void)tint; (void)first_msg; (void)step;
    return false;
}

/* A finger that rests on a node with a menu lifts it over the dimmed page, with the menu beside it, as in the
 * system's own apps. UIKit watches the finger itself and takes it from the engine once the menu opens. */
@interface KuiHeldMenus : NSObject <UIContextMenuInteractionDelegate>
@property(nonatomic) KuiApp app;
@property(nonatomic, strong) UITargetedPreview *preview;
/* The picture of the node stands in this view. Once the menu is open, it goes where the node goes. Before that a node
 * that moves is one that a finger scrolls, and the picture, which looks the same, would only run ahead of it. */
@property(nonatomic, strong) UIView *ground;
@property(nonatomic, copy) NSString *name;
@property(nonatomic) CGPoint from;
@property(nonatomic) BOOL open;
@end

@implementation KuiHeldMenus
- (void)follow {
    KuiAppRec *app = kui_internal_app(self.app);
    double place[4];
    bool covered = false;
    if (self.ground == nil || app == NULL || !kui_native_place(app, self.name.UTF8String, place, &covered)) return;
    CGRect frame = self.ground.frame;
    frame.origin = CGPointMake(place[0] - self.from.x, place[1] - self.from.y);
    if (CGRectEqualToRect(frame, self.ground.frame)) return;
    if (self.open) self.ground.frame = frame;
    else self.ground.hidden = YES;
}

- (void)contextMenuInteraction:(UIContextMenuInteraction *)interaction
    willDisplayMenuForConfiguration:(UIContextMenuConfiguration *)configuration
                           animator:(id<UIContextMenuInteractionAnimating>)animator {
    (void)interaction; (void)configuration; (void)animator;
    self.open = YES;
}

- (void)contextMenuInteraction:(UIContextMenuInteraction *)interaction
       willEndForConfiguration:(UIContextMenuConfiguration *)configuration
                      animator:(id<UIContextMenuInteractionAnimating>)animator {
    (void)interaction; (void)configuration;
    UIView *ground = self.ground;
    [animator addCompletion:^{
        [ground removeFromSuperview];
        if (self.ground != ground) return;
        self.ground = nil;
        self.open = NO;
    }];
}

/* The innermost node with such a menu under a point. */
- (NSString *)nodeAt:(CGPoint)at {
    KuiAppRec *app = kui_internal_app(self.app);
    if (app == NULL || app->slide.phase != KUI_SLIDE_NONE) return nil;
    NSMutableDictionary<NSString *, KuiNativeButton *> *table = kui_native_button_table(app, NO);
    for (int i = kui_hover_test(app, at.x, at.y); i >= 0; i = app->nodes[i].parent)
        for (NSString *name in table)
            if (table[name].held && table[name].menu != nil && kui_node_index(app, name.UTF8String) == i) return name;
    return nil;
}

- (UIContextMenuConfiguration *)contextMenuInteraction:(UIContextMenuInteraction *)interaction
                        configurationForMenuAtLocation:(CGPoint)at {
    NSString *name = [self nodeAt:at];
    KuiAppRec *app = kui_internal_app(self.app);
    double place[4];
    bool covered = false;
    if (name == nil || !kui_native_place(app, name.UTF8String, place, &covered)) return nil;
    UIView *view = interaction.view;
    const KuiNodeRec *node = &app->nodes[kui_node_index(app, name.UTF8String)];
    CGRect rect = CGRectMake(place[0], place[1], place[2], place[3]);
    CGFloat radius = node->style.radius[0];
    /* Words that stand on the page itself get some of it around them. */
    if ((node->style.fill & 0xFF) == 0 && radius == 0.0) {
        rect = CGRectInset(rect, -10.0, -10.0);
        radius = 18.0;
    }
    rect = CGRectIntersection(rect, CGRectInset(view.bounds, 4.0, 0.0));
    if (CGRectIsEmpty(rect)) return nil;
    UIView *picture = [view resizableSnapshotViewFromRect:rect afterScreenUpdates:NO withCapInsets:UIEdgeInsetsZero];
    self.preview = nil;
    if (picture != nil) {
        UIPreviewParameters *look = [UIPreviewParameters new];
        look.backgroundColor = UIColor.clearColor;
        look.visiblePath = [UIBezierPath bezierPathWithRoundedRect:picture.bounds cornerRadius:radius];
        [self.ground removeFromSuperview];
        self.open = NO;
        self.ground = [[UIView alloc] initWithFrame:view.bounds];
        self.ground.userInteractionEnabled = NO;
        self.name = name;
        self.from = CGPointMake(place[0], place[1]);
        [view addSubview:self.ground];
        UIPreviewTarget *target = [[UIPreviewTarget alloc] initWithContainer:self.ground
                                                                      center:CGPointMake(CGRectGetMidX(rect), CGRectGetMidY(rect))];
        self.preview = [[UITargetedPreview alloc] initWithView:picture parameters:look target:target];
    }
    UIMenu *menu = kui_native_button_table(app, NO)[name].menu;
    return [UIContextMenuConfiguration configurationWithIdentifier:name previewProvider:nil
                                                    actionProvider:^UIMenu *(NSArray<UIMenuElement *> *suggested) {
        (void)suggested;
        return menu;
    }];
}

- (UITargetedPreview *)contextMenuInteraction:(UIContextMenuInteraction *)interaction
                                configuration:(UIContextMenuConfiguration *)configuration
        highlightPreviewForItemWithIdentifier:(id<NSCopying>)identifier {
    (void)interaction; (void)configuration; (void)identifier;
    return self.preview;
}

- (UITargetedPreview *)contextMenuInteraction:(UIContextMenuInteraction *)interaction
                                configuration:(UIContextMenuConfiguration *)configuration
        dismissalPreviewForItemWithIdentifier:(id<NSCopying>)identifier {
    (void)interaction; (void)configuration; (void)identifier;
    return self.preview;
}
@end

static const char held_menus;

static void held_menus_watch(KuiAppRec *app) {
    UIView *view = kui_page_controller(app).view;
    if (view == nil) return;
    KuiHeldMenus *menus = objc_getAssociatedObject(view, &held_menus);
    if (menus == nil) {
        menus = [KuiHeldMenus new];
        objc_setAssociatedObject(view, &held_menus, menus, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [view addInteraction:[[UIContextMenuInteraction alloc] initWithDelegate:menus]];
    }
    menus.app = app->handle;
}

bool kui_uikit_menu(KuiAppRec *app, const char *key, const char *items) {
    NSString *lines = [NSString stringWithUTF8String:items];
    KuiNativeButton *record = lines != nil ? native_button_record(app, key) : nil;
    if (record == nil) return false;
    NSMutableArray<NSNumber *> *messages = [NSMutableArray array];
    NSMutableArray<NSArray<NSString *> *> *parts = [NSMutableArray array];
    NSMutableString *entries = [NSMutableString string];
    for (NSString *line in [lines componentsSeparatedByString:@"\n"]) {
        NSArray<NSString *> *part = [line componentsSeparatedByString:@"|"];
        if (part.count < 4) return false;
        [messages addObject:@(part[0].intValue)];
        [parts addObject:part];
        [entries appendFormat:@"%@\n", [line substringFromIndex:part[0].length]];
    }
    record.messages = messages;
    record.menuRequested = YES;
    record.held = [parts[0][1] containsString:@"h"];
    if (record.held) held_menus_watch(app);
    if ([record.entries isEqualToString:entries]) return true;
    record.entries = entries;
    /* A line that starts with s begins a section, and entries with i go into a menu of the entry before them. */
    NSMutableArray<UIMenu *> *sections = [NSMutableArray array];
    NSMutableArray<UIMenuElement *> *section = [NSMutableArray array];
    __weak KuiNativeButton *weak = record;
    for (NSUInteger i = 0; i < parts.count; i++) {
        NSArray<NSString *> *part = parts[i];
        NSString *name = [[part subarrayWithRange:NSMakeRange(3, part.count - 3)] componentsJoinedByString:@"|"];
        UIImage *image = part[2].length > 0 ? [UIImage systemImageNamed:part[2]] : nil;
        UIAction *action = [UIAction actionWithTitle:name image:image identifier:nil handler:^(UIAction *chosen) {
            (void)chosen;
            /* The messages of the newest frame, since a menu stays open while the app draws on. */
            KuiNativeButton *now = weak;
            if (now.app == 0 || i >= now.messages.count) return;
            kui_app_post_press(now.app, now.messages[i].intValue);
        }];
        if ([part[1] containsString:@"d"]) action.attributes |= UIMenuElementAttributesDestructive;
        if ([part[1] containsString:@"o"]) action.attributes |= UIMenuElementAttributesDisabled;
        if ([part[1] containsString:@"c"]) action.state = UIMenuElementStateOn;
        if ([part[1] containsString:@"s"] && section.count > 0) {
            [sections addObject:[UIMenu menuWithTitle:@"" image:nil identifier:nil options:UIMenuOptionsDisplayInline children:section]];
            section = [NSMutableArray array];
        }
        if ([part[1] containsString:@"i"] && section.count > 0) {
            UIMenuElement *above = section.lastObject;
            NSArray<UIMenuElement *> *held = [above isKindOfClass:UIMenu.class] ? ((UIMenu *)above).children : @[];
            [section removeLastObject];
            [section addObject:[UIMenu menuWithTitle:above.title image:above.image identifier:nil options:0
                                            children:[held arrayByAddingObject:action]]];
        } else {
            [section addObject:action];
        }
    }
    if (sections.count > 0)
        [sections addObject:[UIMenu menuWithTitle:@"" image:nil identifier:nil options:UIMenuOptionsDisplayInline children:section]];
    NSArray<UIMenuElement *> *shown = section;
    if (sections.count > 0) shown = sections;
    record.menu = [UIMenu menuWithTitle:@"" children:shown];
    return true;
}

bool kui_uikit_menu_open(KuiAppRec *app, const char *key) {
    if (@available(iOS 17.4, *)) {
        UIViewController *root = kui_page_controller(app);
        NSString *name = [NSString stringWithUTF8String:key];
        KuiNativeButton *record = name != nil ? kui_native_button_table(app, NO)[name] : nil;
        double rect[4];
        bool covered = false;
        if (record.held && record.menu != nil) return true; /* UIKit opens it */
        if (root == nil || record.menu == nil || record.look != nil || !kui_native_place(app, key, rect, &covered)) return false;
        if (record.button == nil) {
            record.button = [UIButton buttonWithType:UIButtonTypeCustom];
            record.button.accessibilityElementsHidden = YES;
            record.view = record.button;
            [root.view addSubview:record.button];
        }
        /* The finger stays with the engine, which scrolls the list around the node. */
        record.button.userInteractionEnabled = YES;
        record.button.frame = CGRectMake(rect[0], rect[1], rect[2], rect[3]);
        record.button.menu = record.menu;
        record.button.showsMenuAsPrimaryAction = YES;
        [record.button performPrimaryAction];
        record.button.userInteractionEnabled = NO;
        return true;
    }
    return false;
}

void kui_native_platform_sync_buttons(KuiAppRec *app) {
    UIView *page = kui_page_controller(app).view;
    if (page != nil) [(KuiHeldMenus *)objc_getAssociatedObject(page, &held_menus) follow];
    NSMutableDictionary<NSString *, KuiNativeButton *> *table = kui_native_button_table(app, NO);
    NSMutableArray<NSString *> *gone = nil;
    for (NSString *name in table) {
        KuiNativeButton *record = table[name];
        double rect[4];
        bool covered = true;
        BOOL placed = (record.requested || record.menuRequested) && kui_native_place(app, name.UTF8String, rect, &covered);
        BOOL shown = record.requested && placed && !covered;
        if (record.look == nil) { /* only a menu */
            if (placed) record.button.frame = CGRectMake(rect[0], rect[1], rect[2], rect[3]);
        } else if (placed) {
            CGRect frame = CGRectMake(rect[0], rect[1], rect[2], rect[3]);
            if (!CGRectEqualToRect(record.view.frame, frame)) record.view.frame = frame;
            UIMenu *menu = record.menuRequested ? record.menu : nil;
            if (record.button.menu != menu) {
                record.button.menu = menu;
                record.button.showsMenuAsPrimaryAction = menu != nil;
            }
            record.button.enabled = record.msg > 0 || menu != nil;
        }
        if (!record.menuRequested) { record.menu = nil; record.entries = nil; }
        if (record.look != nil && shown != record.shown) {
            /* Glass comes and goes softly, as in the bars of the system. */
            record.shown = shown;
            UIView *view = record.view;
            __weak KuiNativeButton *weak = record;
            if (shown) view.hidden = NO;
            view.userInteractionEnabled = shown;
            [UIView animateWithDuration:app->reduced_motion ? 0.0 : shown ? 0.28 : 0.18 delay:0.0
                                options:UIViewAnimationOptionBeginFromCurrentState | UIViewAnimationOptionAllowUserInteraction
                             animations:^{ view.alpha = shown ? 1.0 : 0.0; }
                             completion:^(BOOL finished) { (void)finished; if (!weak.shown) view.hidden = YES; }];
        }
        if (!record.requested && !record.menuRequested && (record.look == nil || (!record.shown && record.view.hidden))) {
            if (gone == nil) gone = [NSMutableArray array];
            [gone addObject:name];
        }
        record.requested = record.menuRequested = NO;
    }
    for (NSString *name in gone) {
        table[name].app = 0;
        [table[name].view removeFromSuperview];
        [table removeObjectForKey:name];
    }
}

void kui_native_platform_buttons_clear(KuiAppRec *app) {
    if (app == NULL || app->native_buttons == NULL) return;
    NSMutableDictionary<NSString *, KuiNativeButton *> *table =
        (__bridge_transfer NSMutableDictionary<NSString *, KuiNativeButton *> *)app->native_buttons;
    app->native_buttons = NULL;
    for (KuiNativeButton *record in table.allValues) {
        record.app = 0;
        [record.view removeFromSuperview];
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

/* The alert that the app keeps open. kui_uikit_question opens it once, and kui_uikit_question_sync closes it when a
 * frame no longer asks for it. */
@interface KuiQuestion : NSObject
@property(nonatomic) KuiApp app;
@property(nonatomic, copy) NSString *key;
@property(nonatomic, copy) NSArray<NSNumber *> *messages; /* of the newest frame */
@property(nonatomic, strong) UIAlertController *alert;
@property(nonatomic, strong) NSMutableData *text; /* kept for the app, which reads it after the alert is gone */
@property(nonatomic) BOOL requested;
@end

@implementation KuiQuestion
@end

static KuiQuestion *question_of(KuiAppRec *app) { return (__bridge KuiQuestion *)app->native_question; }

static void question_keep_text(KuiQuestion *record) {
    const char *text = record.alert.textFields.firstObject.text.UTF8String;
    if (text == NULL) text = "";
    record.text = [NSMutableData dataWithBytes:text length:strlen(text) + 1];
}

bool kui_uikit_question(KuiAppRec *app, const char *key, const char *title, const char *about, bool field,
                        const char *value, const char *hint, const char *buttons) {
    NSString *name = [NSString stringWithUTF8String:key], *lines = [NSString stringWithUTF8String:buttons];
    if (name == nil || lines == nil) return false;
    NSMutableArray<NSArray<NSString *> *> *parts = [NSMutableArray array];
    NSMutableArray<NSNumber *> *messages = [NSMutableArray array];
    for (NSString *line in [lines componentsSeparatedByString:@"\n"]) {
        NSArray<NSString *> *part = [line componentsSeparatedByString:@"|"];
        if (part.count < 3) return false;
        [parts addObject:part];
        [messages addObject:@(part[0].intValue)];
    }
    KuiQuestion *open = question_of(app);
    if (open != nil && [open.key isEqualToString:name]) {
        open.messages = messages;
        open.requested = YES;
        return true;
    }
    UIViewController *root = kui_root_view_controller(app);
    if (root == nil || root.isBeingDismissed) return true; /* the one before is still closing, so a later frame opens it */
    if (open != nil) return true;
    KuiQuestion *record = [KuiQuestion new];
    record.app = app->handle;
    record.key = name;
    record.messages = messages;
    record.requested = YES;
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:[NSString stringWithUTF8String:title]
        message:about[0] != '\0' ? [NSString stringWithUTF8String:about] : nil preferredStyle:UIAlertControllerStyleAlert];
    record.alert = alert;
    __weak KuiQuestion *weak = record;
    for (NSUInteger i = 0; i < parts.count; i++) {
        NSArray<NSString *> *part = parts[i];
        NSString *words = [[part subarrayWithRange:NSMakeRange(2, part.count - 2)] componentsJoinedByString:@"|"];
        UIAlertActionStyle style = [part[1] containsString:@"c"] ? UIAlertActionStyleCancel
            : [part[1] containsString:@"d"] ? UIAlertActionStyleDestructive : UIAlertActionStyleDefault;
        UIAlertAction *action = [UIAlertAction actionWithTitle:words style:style handler:^(UIAlertAction *chosen) {
            (void)chosen;
            KuiQuestion *now = weak;
            if (now == nil || now.app == 0 || i >= now.messages.count) return;
            question_keep_text(now);
            now.alert = nil;
            kui_app_post_press(now.app, now.messages[i].intValue);
        }];
        [alert addAction:action];
        if (field && style == UIAlertActionStyleDefault && alert.preferredAction == nil) alert.preferredAction = action;
    }
    if (field) {
        NSString *first = [NSString stringWithUTF8String:value], *shown = [NSString stringWithUTF8String:hint];
        [alert addTextFieldWithConfigurationHandler:^(UITextField *line) {
            line.text = first;
            line.placeholder = shown;
            line.clearButtonMode = UITextFieldViewModeWhileEditing;
        }];
    }
    app->native_question = (__bridge_retained void *)record;
    [root presentViewController:alert animated:!app->reduced_motion completion:nil];
    return true;
}

const char *kui_uikit_question_text(KuiAppRec *app) {
    KuiQuestion *record = question_of(app);
    if (record == nil) return "";
    if (record.alert != nil) question_keep_text(record);
    return record.text != nil ? record.text.bytes : "";
}

void kui_uikit_question_sync(KuiAppRec *app) {
    KuiQuestion *record = question_of(app);
    if (record == nil) return;
    if (!record.requested) kui_uikit_question_clear(app);
    record.requested = NO;
}

void kui_uikit_question_clear(KuiAppRec *app) {
    if (app->native_question == NULL) return;
    KuiQuestion *record = (__bridge_transfer KuiQuestion *)app->native_question;
    app->native_question = NULL;
    record.app = 0;
    [record.alert.presentingViewController dismissViewControllerAnimated:!app->reduced_motion completion:nil];
}

/* Native switches: a UISwitch added to the root view. kui_native_platform_switch records the request and applies
 * the passed state only when it differs from the state passed last frame. kui_native_platform_sync_switches runs
 * after layout in kui_frame_end, centres each requested switch on its layout node and hides the rest. */
@interface KuiNativeSwitch : NSObject
@property(nonatomic) KuiApp app;
@property(nonatomic) int msg;
@property(nonatomic) int passedOn;
@property(nonatomic) uint32_t tint;
@property(nonatomic) BOOL requested;
@property(nonatomic, strong) UISwitch *toggle;
- (void)changed;
@end

@implementation KuiNativeSwitch
- (void)changed {
    if (self.app != 0) kui_app_post_press(self.app, self.msg);
}
@end

static NSMutableDictionary<NSString *, KuiNativeSwitch *> *kui_native_switch_table(KuiAppRec *app, BOOL create) {
    if (app->native_switches == NULL) {
        if (!create) return nil;
        app->native_switches = (__bridge_retained void *)[NSMutableDictionary dictionary];
    }
    return (__bridge NSMutableDictionary<NSString *, KuiNativeSwitch *> *)app->native_switches;
}

bool kui_native_platform_switch(KuiAppRec *app, const char *key, bool on, uint32_t tint, int msg) {
    UIViewController *root = kui_page_controller(app);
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
    record.toggle.enabled = msg > 0;
    if (record.tint != tint) {
        record.tint = tint;
        record.toggle.onTintColor = tint != 0 ? kui_native_button_color(tint) : nil;
    }
    record.requested = YES;
    if (record.passedOn != (on ? 1 : 0)) {
        /* A press on the row around it moves the switch as a press on the switch does. */
        BOOL moves = record.passedOn >= 0 && !record.toggle.hidden;
        record.passedOn = on ? 1 : 0;
        [record.toggle setOn:on animated:moves];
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
        double rect[4];
        bool covered = true;
        BOOL shown = record.requested && kui_native_place(app, name.UTF8String, rect, &covered) && !covered;
        if (shown) record.toggle.center = CGPointMake(rect[0] + rect[2] / 2.0, rect[1] + rect[3] / 2.0);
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
        configuration.title = kui_said(@"Dismiss", nil);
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
