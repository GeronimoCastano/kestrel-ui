/* The system's own text controls on iOS. While a field has the keyboard, a text view of UIKit stands in it with the
 * font, the colour and the room of the field. The system then gives the caret, the loupe, the handles, the edit menu, what
 * was copied over the keyboard, AutoFill, dictation and undo, exactly as in any other app. The engine draws the box of the
 * field, its placeholder, and its text again once the keyboard is gone.
 *
 * The app keeps the text. What the system changes reaches it as KUI_EVENT_TEXT_EDIT, with the whole text and the
 * selection, and what the app changes goes back into the view after the next frame. */
#import <CoreText/CoreText.h>
#import <UIKit/UIKit.h>
#include "../internal.h"
#include <SDL3/SDL.h>
#include <math.h>

/* The places that the next frames show. */
#define KUI_TEXT_PLACES 6

@protocol KuiFieldView <UITextInput, UITextInputTraits>
@property(nonatomic, copy) NSString *text;
@property(nonatomic, strong) UIFont *font;
@end

@interface KuiFieldLine : UITextField <KuiFieldView>
@property(nonatomic) UIEdgeInsets room;
@end

@implementation KuiFieldLine
- (CGRect)textRectForBounds:(CGRect)bounds { return UIEdgeInsetsInsetRect(bounds, self.room); }
- (CGRect)editingRectForBounds:(CGRect)bounds { return UIEdgeInsetsInsetRect(bounds, self.room); }
@end

@interface KuiFieldPage : UITextView <KuiFieldView>
@end

@implementation KuiFieldPage
@end

/* What of the field is in sight. Touches end here: the engine would take them for presses on the field beneath. */
@interface KuiFieldFrame : UIView <UITextViewDelegate, UITextFieldDelegate>
@property(nonatomic) KuiAppRec *app;
@property(nonatomic) uint64_t identity;
@property(nonatomic, strong) UIView<KuiFieldView> *view;
@property(nonatomic) BOOL changed;            /* the app has not heard of it yet */
@property(nonatomic) BOOL pushing;            /* the change comes from the app */
@property(nonatomic) unsigned long long told; /* the frame in which the app heard of the last change */
@property(nonatomic) unsigned long long done; /* the frame in which Return ended a single line, or 0 */
@property(nonatomic) NSInteger from, to;      /* the selection that the app last had, in bytes */
@end

@implementation KuiFieldFrame {
    CGPoint place[KUI_TEXT_PLACES];
    double at[KUI_TEXT_PLACES];
    int places;
}

/* SDL's view takes the keys of a keyboard that is plugged in, and then the system types nothing. SDL hears of the
 * keys another way. */
- (UIResponder *)nextResponder { return self.window ?: [super nextResponder]; }

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { (void)touches; (void)event; }
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { (void)touches; (void)event; }
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { (void)touches; (void)event; }
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { (void)touches; (void)event; }

- (void)tell {
    if (self.pushing || self.app == NULL) return;
    self.changed = YES;
    kui_wake(self.app->handle);
}
- (void)textViewDidChange:(UITextView *)view { (void)view; [self tell]; }
- (void)textViewDidChangeSelection:(UITextView *)view { (void)view; [self tell]; }
- (void)lineChanged { [self tell]; }
- (void)textFieldDidChangeSelection:(UITextField *)field { (void)field; [self tell]; }

- (BOOL)textFieldShouldReturn:(UITextField *)field {
    (void)field;
    if (self.app != NULL) {
        self.done = self.app->frame + 1;
        SDL_Event event = {0};
        event.key.windowID = SDL_GetWindowID(self.app->window);
        event.key.scancode = SDL_SCANCODE_RETURN;
        event.key.key = SDLK_RETURN;
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.down = true;
        SDL_PushEvent(&event);
        event.type = SDL_EVENT_KEY_UP;
        event.key.down = false;
        SDL_PushEvent(&event);
    }
    return NO;
}

/* The system took the keyboard away. */
- (void)ended:(UIView *)view {
    if (self.pushing || self.app == NULL || view != self.view) return;
    kui_press_focus(self.app, -1);
    kui_wake(self.app->handle);
}
- (void)textViewDidEndEditing:(UITextView *)view { [self ended:view]; }
- (void)textFieldDidEndEditing:(UITextField *)field { [self ended:field]; }

/* Moves with the page. A view of UIKit shows its new place at once and the page two frames later, so the view keeps
 * to the places of the frames that are still on their way. */
- (void)moveTo:(CGPoint)center {
    double now = CACurrentMediaTime(), shown = kui_uikit_frame_shown_time();
    CGPoint last = places > 0 ? place[places - 1] : self.layer.position;
    if (places == 0 && CGPointEqualToPoint(last, center)) return;
    if (places == 0) { place[0] = last; at[0] = 0.0; places = 1; }
    if (!CGPointEqualToPoint(last, center)) {
        if (places == KUI_TEXT_PLACES) {
            memmove(place, place + 1, sizeof(place) - sizeof(place[0]));
            memmove(at, at + 1, sizeof(at) - sizeof(at[0]));
            places--;
        }
        place[places] = center;
        at[places++] = shown;
    }
    while (places > 1 && at[1] <= now) {
        memmove(place, place + 1, sizeof(place) - sizeof(place[0]));
        memmove(at, at + 1, sizeof(at) - sizeof(at[0]));
        places--;
    }
    [self.layer removeAnimationForKey:@"place"];
    self.layer.position = center;
    if (places <= 1) { places = 0; return; }
    double length = at[places - 1] - now;
    NSMutableArray *values = [NSMutableArray array], *times = [NSMutableArray arrayWithObject:@0];
    for (int i = 0; i < places; i++) {
        [values addObject:[NSValue valueWithCGPoint:place[i]]];
        if (i > 0) [times addObject:@((at[i] - now) / length)];
    }
    [values removeLastObject];
    CAKeyframeAnimation *wait = [CAKeyframeAnimation animationWithKeyPath:@"position"];
    wait.calculationMode = kCAAnimationDiscrete;
    wait.values = values;
    wait.keyTimes = times;
    wait.duration = length;
    [self.layer addAnimation:wait forKey:@"place"];
}
- (void)stopMoving { places = 0; [self.layer removeAnimationForKey:@"place"]; }
@end

static KuiFieldFrame *field;

static UIColor *color(uint32_t rgba) {
    return [UIColor colorWithRed:(rgba >> 24) / 255.0 green:((rgba >> 16) & 0xFF) / 255.0
                            blue:((rgba >> 8) & 0xFF) / 255.0 alpha:(rgba & 0xFF) / 255.0];
}

/* The font that the engine draws the field with. */
static UIFont *font_of(KuiAppRec *app, const KuiNodeRec *node) {
    double size = node->style.font_size;
    int weight = node->style.font_weight > 0 ? node->style.font_weight : 400;
    UIFont *system = [UIFont systemFontOfSize:size weight:UIFontWeightRegular];
    if (weight != 400) {
        static const double weights[] = {-0.8, -0.6, -0.4, 0.0, 0.23, 0.3, 0.4, 0.56, 0.62};
        int step = weight / 100 - 1;
        system = [UIFont systemFontOfSize:size weight:weights[step < 0 ? 0 : step > 8 ? 8 : step]];
    }
    int family = node->style.font_family;
    if (family == 4) return system;
    if (family == 5 || family == 6) {
        UIFontDescriptor *design = [system.fontDescriptor fontDescriptorWithDesign:
            family == 5 ? UIFontDescriptorSystemDesignMonospaced : UIFontDescriptorSystemDesignRounded];
        return design != nil ? [UIFont fontWithDescriptor:design size:size] : system;
    }
    int face = kui_family_face_for(app, family, node->style.italic);
    if (face < 0 || app->face_path[face][0] == '\0') return system;
    NSURL *file = [NSURL fileURLWithPath:[NSString stringWithUTF8String:app->face_path[face]]];
    NSArray *all = (__bridge_transfer NSArray *)CTFontManagerCreateFontDescriptorsFromURL((__bridge CFURLRef)file);
    if ((NSInteger)all.count <= app->face_file_index[face]) return system;
    NSDictionary *axes = @{(id)kCTFontVariationAttribute: @{@(0x77676874): @(weight)}}; /* 'wght' */
    CTFontDescriptorRef with = CTFontDescriptorCreateCopyWithAttributes(
        (__bridge CTFontDescriptorRef)all[(NSUInteger)app->face_file_index[face]], (__bridge CFDictionaryRef)axes);
    UIFont *font = (__bridge_transfer UIFont *)CTFontCreateWithFontDescriptor(with, size, NULL);
    CFRelease(with);
    return font ?: system;
}

static NSInteger bytes_to(NSString *text, NSInteger units) {
    units = MIN(MAX(units, 0), (NSInteger)text.length);
    return (NSInteger)[[text substringToIndex:(NSUInteger)units] lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
}

static NSInteger units_to(const char *text, int bytes) {
    NSString *before = [[NSString alloc] initWithBytes:text length:(NSUInteger)MAX(bytes, 0) encoding:NSUTF8StringEncoding];
    return (NSInteger)before.length;
}

/* Half a pair of an emoji has no UTF-8. */
static NSString *clean(NSString *text) {
    if (text == nil) return @"";
    if ([text canBeConvertedToEncoding:NSUTF8StringEncoding]) return text;
    NSData *data = [text dataUsingEncoding:NSUTF8StringEncoding allowLossyConversion:YES];
    return [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] ?: @"";
}

static void traits(UIView<KuiFieldView> *view, int kind, const KuiStyle *style, bool multiline) {
    UIKeyboardType keyboard = UIKeyboardTypeDefault;
    UITextContentType content = nil;
    switch (kind) {
    case KUI_INPUT_NAME: content = UITextContentTypeName; break;
    case KUI_INPUT_EMAIL: keyboard = UIKeyboardTypeEmailAddress; content = UITextContentTypeEmailAddress; break;
    case KUI_INPUT_USERNAME: content = UITextContentTypeUsername; break;
    case KUI_INPUT_NUMBER: keyboard = UIKeyboardTypeDecimalPad; break;
    case KUI_INPUT_PHONE: keyboard = UIKeyboardTypePhonePad; content = UITextContentTypeTelephoneNumber; break;
    case KUI_INPUT_URL: keyboard = UIKeyboardTypeURL; content = UITextContentTypeURL; break;
    default: break;
    }
    view.keyboardType = keyboard;
    view.textContentType = content;
    view.returnKeyType = kind == KUI_INPUT_SEARCH ? UIReturnKeySearch : UIReturnKeyDefault;
    bool plain = (kind == KUI_INPUT_TEXT || kind == KUI_INPUT_SEARCH) && style->input_autocorrect;
    view.autocorrectionType = plain ? UITextAutocorrectionTypeDefault : UITextAutocorrectionTypeNo;
    view.spellCheckingType = plain ? UITextSpellCheckingTypeDefault : UITextSpellCheckingTypeNo;
    int capitals = style->input_capitalization;
    if (capitals == 0) capitals = kind == KUI_INPUT_NAME ? SDL_CAPITALIZE_WORDS
                                : kind == KUI_INPUT_TEXT && multiline ? SDL_CAPITALIZE_SENTENCES : SDL_CAPITALIZE_NONE;
    view.autocapitalizationType = capitals == SDL_CAPITALIZE_WORDS ? UITextAutocapitalizationTypeWords
                                : capitals == SDL_CAPITALIZE_SENTENCES ? UITextAutocapitalizationTypeSentences
                                : capitals == SDL_CAPITALIZE_LETTERS ? UITextAutocapitalizationTypeAllCharacters
                                : UITextAutocapitalizationTypeNone;
}

/* Passwords and codes keep the hidden field of SDL, which the system fills in. */
static bool takes(const KuiAppRec *app, int index) {
    if (!app->native_text || index < 0 || index >= app->node_count) return false;
    const KuiNodeRec *node = &app->nodes[index];
    int kind = node->style.input_type;
    return node->kind == KUI_INPUT && !node->disabled && !node->hidden && !node->secure && !node->style.vertical_lr &&
           !(node->multiline && node->style.gutter_width > 0.0) && kind != KUI_INPUT_PASSWORD &&
           kind != KUI_INPUT_NEW_PASSWORD && (kind < KUI_INPUT_PIN || kind == KUI_INPUT_PHONE ||
           kind == KUI_INPUT_URL || kind == KUI_INPUT_SEARCH);
}

bool kui_uikit_text_holds(const KuiAppRec *app, const KuiNodeRec *node) {
    return field.view != nil && field.app == app && app->focused == (int)(node - app->nodes) &&
           field.identity == app->focus_identity && takes(app, app->focused);
}

/* Whether the system shows the text now. Under a dialog or a message of the page the engine draws it: a view of the system
 * stands over everything that the engine draws. */
bool kui_uikit_text_shows(const KuiAppRec *app, const KuiNodeRec *node) {
    return kui_uikit_text_holds(app, node) && field.alpha > 0.0;
}

/* Whether a finger that scrolls takes the keyboard of the field along. */
bool kui_uikit_text_pulls(const KuiAppRec *app) {
    return app->focused >= 0 && app->focused < app->node_count && kui_uikit_text_holds(app, &app->nodes[app->focused]);
}

static bool covered(KuiAppRec *app, int index) {
    const KuiNodeRec *node = &app->nodes[index];
    for (int part = 1; part < 4; part++) {
        double at[4] = {node->x + node->w * part / 4.0, node->y + node->h * 0.5, 0.0, 0.0};
        kui_transform_rect(node->transform, at);
        int hit = kui_hit_test(app, at[0], at[1]);
        if (hit < 0 || hit == index) continue;
        int around = node->parent;
        while (around >= 0 && around != hit) around = app->nodes[around].parent;
        if (around < 0) return true;
    }
    return false;
}

static UIView<KuiFieldView> *make_view(KuiAppRec *app, const KuiNodeRec *node) {
    UIFont *font = font_of(app, node);
    double left = kui_input_inset(node, 0), right = kui_input_inset(node, 2);
    if (!node->multiline) {
        KuiFieldLine *line = [[KuiFieldLine alloc] initWithFrame:CGRectZero];
        line.room = UIEdgeInsetsMake(0.0, left, 0.0, right);
        line.font = font;
        line.textColor = color(node->style.text_color);
        line.delegate = field;
        [line addTarget:field action:@selector(lineChanged) forControlEvents:UIControlEventEditingChanged];
        return line;
    }
    KuiFieldPage *page = [[KuiFieldPage alloc] initWithFrame:CGRectZero];
    page.backgroundColor = UIColor.clearColor;
    double top = kui_field_top(node, kui_text_node_line_box(app, node));
    page.textContainer.lineFragmentPadding = 0.0;
    page.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    page.showsVerticalScrollIndicator = NO;
    page.font = font;
    page.textColor = color(node->style.text_color);
    NSMutableParagraphStyle *lines = [NSMutableParagraphStyle new];
    lines.minimumLineHeight = lines.maximumLineHeight = kui_text_node_line_box(app, node);
    /* The system puts the room of a taller line above its letters, and the engine puts half of it below. */
    double raise = fmax(0.0, (lines.minimumLineHeight - font.lineHeight) * 0.5);
    page.textContainerInset = UIEdgeInsetsMake(top - raise, left, top + raise, right);
    page.typingAttributes = @{NSFontAttributeName: font, NSForegroundColorAttributeName: page.textColor,
                              NSParagraphStyleAttributeName: lines};
    page.delegate = field;
    return page;
}

static void put_selection(const KuiNodeRec *node) {
    UIView<KuiFieldView> *view = field.view;
    NSInteger from = units_to(node->text, node->selection_start), to = units_to(node->text, node->selection_end);
    if (node->selection_start == node->selection_end) from = to = units_to(node->text, node->caret_index);
    UITextPosition *a = [view positionFromPosition:view.beginningOfDocument offset:MIN(from, to)];
    UITextPosition *b = [view positionFromPosition:view.beginningOfDocument offset:MAX(from, to)];
    if (a != nil && b != nil) view.selectedTextRange = [view textRangeFromPosition:a toPosition:b];
}

static void remember(const KuiNodeRec *node) {
    field.from = node->selection_start;
    field.to = node->caret_index;
}

/* Puts the view where the field is. What the page cuts off of the field, it cuts off of the view. */
static void place_view(KuiAppRec *app, const KuiNodeRec *node) {
    double rect[4] = {node->x, node->y, node->w, node->h};
    kui_transform_rect(node->transform, rect);
    rect[0] = kui_mirror_from_window(app, node, rect[0], rect[2]);
    CGRect whole = CGRectMake(rect[0], rect[1], rect[2], rect[3]), seen = whole;
    for (int i = node->parent; i >= 0 && i < app->node_count; i = app->nodes[i].parent) {
        const KuiNodeRec *around = &app->nodes[i];
        if (around->kind != KUI_SCROLL && !around->clip) continue;
        double edge[4] = {around->x, around->y, around->w, around->h};
        kui_transform_rect(around->transform, edge);
        edge[0] = kui_mirror_from_window(app, around, edge[0], edge[2]);
        seen = CGRectIntersection(seen, CGRectMake(edge[0], edge[1], edge[2], edge[3]));
    }
    if (CGRectIsNull(seen)) seen = CGRectMake(rect[0], rect[1], 0.0, 0.0);
    CGRect bounds = CGRectMake(0.0, 0.0, seen.size.width, seen.size.height);
    CGRect inside = CGRectMake(whole.origin.x - seen.origin.x, whole.origin.y - seen.origin.y, whole.size.width, whole.size.height);
    [CATransaction begin];
    CATransaction.disableActions = YES;
    if (!CGRectEqualToRect(field.bounds, bounds)) field.bounds = bounds;
    if (!CGRectEqualToRect(field.view.frame, inside)) {
        field.view.frame = inside;
        if ([field.view isKindOfClass:KuiFieldPage.class]) {
            KuiFieldPage *page = (KuiFieldPage *)field.view;
            [page layoutIfNeeded];
            double most = fmax(0.0, page.contentSize.height - inside.size.height);
            if (page.contentOffset.y > most) page.contentOffset = CGPointMake(0.0, most);
        }
    }
    [field moveTo:CGPointMake(CGRectGetMidX(seen), CGRectGetMidY(seen))];
    [CATransaction commit];
}

static void leave(void) {
    if (field.view == nil) return;
    field.pushing = YES;
    UIView *view = field.view;
    field.view = nil;
    field.changed = NO;
    field.identity = 0;
    [view resignFirstResponder];
    [view removeFromSuperview];
    [field removeFromSuperview];
    [field stopMoving];
    field.pushing = NO;
}

bool kui_uikit_text_sync(KuiAppRec *app, bool drawn) {
    int index = app->focused;
    UIWindow *window = (__bridge UIWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    UIView *root = window.rootViewController.view;
    if (root == nil || !takes(app, index)) {
        if (field.app == app) leave();
        return false;
    }
    if (field == nil) {
        field = [[KuiFieldFrame alloc] initWithFrame:CGRectZero];
        field.clipsToBounds = YES;
    }
    const KuiNodeRec *node = &app->nodes[index];
    BOOL page = [field.view isKindOfClass:KuiFieldPage.class];
    if (field.view == nil || field.app != app || field.identity != app->focus_identity || page != (node->multiline != 0)) {
        UIView *before = field.view;
        field.pushing = YES;
        field.app = app;
        field.identity = app->focus_identity;
        field.changed = NO;
        field.done = 0;
        field.alpha = 1.0;
        field.told = app->frame;
        field.view = make_view(app, node);
        traits(field.view, node->style.input_type, &node->style, node->multiline);
        [field stopMoving];
        field.view.accessibilityLabel = [NSString stringWithUTF8String:kui_accessibility_name(app, index)];
        field.view.accessibilityIdentifier = [NSString stringWithUTF8String:node->key];
        [field addSubview:field.view];
        if (field.superview != root) [root addSubview:field];
        place_view(app, node);
        [field stopMoving];
        field.view.text = [NSString stringWithUTF8String:node->text];
        [field.view becomeFirstResponder];
        put_selection(node);
        remember(node);
        [before removeFromSuperview];
        field.pushing = NO;
        return true;
    }
    /* Return ends the writing, as in the fields of iOS, unless the app has moved the keyboard to another field by now. */
    if (drawn && field.done != 0 && app->frame > field.done) {
        field.done = 0;
        kui_clear_focus(app->handle);
        leave();
        kui_wake(app->handle);
        return false;
    }
    place_view(app, node);
    field.alpha = covered(app, index) ? 0.0 : 1.0;
    UIColor *ink = color(node->style.text_color);
    field.pushing = YES;
    if (page && ![((KuiFieldPage *)field.view).textColor isEqual:ink]) ((KuiFieldPage *)field.view).textColor = ink;
    else if (!page && ![((KuiFieldLine *)field.view).textColor isEqual:ink]) ((KuiFieldLine *)field.view).textColor = ink;
    /* The app has drawn a frame since it heard of the last change, so what the field holds now is its word. */
    if (drawn && !field.changed && app->frame > field.told + 1 && field.view.markedTextRange == nil) {
        NSString *text = [NSString stringWithUTF8String:node->text] ?: @"";
        if (![clean(field.view.text) isEqualToString:text]) {
            field.view.text = text;
            put_selection(node);
        } else if (node->selection_start != field.from || node->caret_index != field.to) {
            put_selection(node);
        }
        remember(node);
    }
    field.pushing = NO;
    return true;
}

/* The change that the app has not heard of, as an event. */
bool kui_uikit_text_take(KuiAppRec *app) {
    if (field.view == nil || field.app != app || !field.changed) return false;
    field.changed = NO;
    if (!kui_uikit_text_holds(app, &app->nodes[app->focused >= 0 ? app->focused : 0])) return false;
    UIView<KuiFieldView> *view = field.view;
    NSString *text = clean(view.text);
    NSInteger from = [view offsetFromPosition:view.beginningOfDocument toPosition:view.selectedTextRange.start];
    NSInteger to = [view offsetFromPosition:view.beginningOfDocument toPosition:view.selectedTextRange.end];
    field.told = app->frame;
    field.from = bytes_to(text, from);
    field.to = bytes_to(text, to);
    app->event_kind = KUI_EVENT_TEXT_EDIT;
    app->event_node = app->focused;
    app->event_key = (int)field.from;
    app->event_preedit_caret = (int)field.to;
    kui_event_text_set(app, text.UTF8String ?: "");
    return true;
}

/* A finger rested on a field that did not have the keyboard yet. The system's menu opens, as on any field. */
bool kui_uikit_text_menu(KuiAppRec *app) {
    if (field.view == nil || field.app != app) return false;
    for (id<UIInteraction> one in field.view.interactions) {
        if (@available(iOS 16.0, *)) {
            if (![one isKindOfClass:UIEditMenuInteraction.class]) continue;
            CGRect caret = [field.view caretRectForPosition:field.view.selectedTextRange.start];
            [(UIEditMenuInteraction *)one presentEditMenuWithConfiguration:
                [UIEditMenuConfiguration configurationWithIdentifier:nil
                    sourcePoint:CGPointMake(CGRectGetMidX(caret), CGRectGetMinY(caret))]];
            return true;
        }
    }
    return false;
}
