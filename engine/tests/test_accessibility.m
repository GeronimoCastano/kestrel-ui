#import <Cocoa/Cocoa.h>
#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <math.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static KuiNode saveNode, modalNode;
static const char *saveLabel = "Save changes", *insertedText = "Inserted before existing controls", *volumeText = "40%";
static bool saveDisabled;

static KuiNode button(KuiApp app, KuiNode root, const char *key, const char *label, int msg) {
    KuiNode node = kui_node(app, KUI_BUTTON, root, key);
    kui_node_text(app, node, label);
    kui_node_role(app, node, "button");
    kui_node_label(app, node, label);
    kui_node_msg(app, node, msg);
    kui_node_f32(app, node, KUI_PROP_WIDTH, 120);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, 44);
    return node;
}

static void render(KuiApp app, BOOL insert, BOOL modal, BOOL trap) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 18);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 12);
    if (insert) {
        KuiNode text = kui_node(app, KUI_TEXT, root, "inserted");
        kui_node_text(app, text, insertedText);
    }
    saveNode = button(app, root, "save", saveLabel, 9);
    kui_node_flag(app, saveNode, KUI_FLAG_DISABLED, saveDisabled);
    KuiNode secure = kui_node(app, KUI_INPUT, root, "password");
    kui_node_secure(app, secure, true);
    kui_node_text(app, secure, "never-expose-this-password");
    kui_node_label(app, secure, "never-expose-this-label");
    kui_node_preedit(app, secure, "never-expose-this-preedit", 0);
    kui_node_f32(app, secure, KUI_PROP_WIDTH, 240);
    kui_node_f32(app, secure, KUI_PROP_HEIGHT, 44);
    KuiNode volume = button(app, root, "volume", "Volume", 14);
    kui_node_role(app, volume, "slider");
    kui_node_value_text(app, volume, volumeText);
    KuiNode disabled = kui_node(app, KUI_COLUMN, root, "disabled-group");
    kui_node_flag(app, disabled, KUI_FLAG_DISABLED, true);
    button(app, disabled, "disabled", "Disabled child", 10);
    KuiNode hidden = kui_node(app, KUI_COLUMN, root, "hidden-group");
    kui_node_flag(app, hidden, KUI_FLAG_HIDDEN, true);
    button(app, hidden, "hidden", "Hidden child", 11);
    /* A pressable box with no label takes its name from the text inside it. */
    KuiNode card = kui_node(app, KUI_COLUMN, root, "card");
    kui_node_msg(app, card, 13);
    KuiNode cardBody = kui_node(app, KUI_COLUMN, card, "card-body");
    KuiNode cardSecret = kui_node(app, KUI_INPUT, cardBody, "card-secret");
    kui_node_secure(app, cardSecret, true);
    kui_node_text(app, cardSecret, "never-expose-this-password");
    kui_node_f32(app, cardSecret, KUI_PROP_HEIGHT, 20);
    KuiNode cardTitle = kui_node(app, KUI_TEXT, cardBody, "card-title");
    kui_node_text(app, cardTitle, "Open the album");
    if (modal) {
        modalNode = kui_node(app, KUI_COLUMN, root, "modal");
        kui_node_role(app, modalNode, "dialog");
        button(app, modalNode, "confirm", "Confirm action", 12);
        if (trap) CHECK(kui_focus_scope_push(app, modalNode));
    }
    kui_frame_end(app);
}

static NSAccessibilityElement *find(NSView *view, NSString *label) {
    for (NSAccessibilityElement *element in view.accessibilityChildren)
        if ([element.accessibilityLabel isEqualToString:label]) return element;
    return nil;
}

int main(void) {
    @autoreleasepool {
        KuiApp app = kui_app_create("accessibility", 400, 350, 0);
        if (!app) return 1;
        render(app, NO, NO, NO);
        SDL_Window *window = kui_app_native_window(app);
        NSWindow *native = (__bridge NSWindow *)SDL_GetPointerProperty(
            SDL_GetWindowProperties(window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
        CHECK(native != nil);
        NSView *view = native.contentView;
        NSAccessibilityElement *save = find(view, @"Save changes");
        NSAccessibilityElement *secure = find(view, @"Secure field");
        NSAccessibilityElement *disabled = find(view, @"Disabled child");
        CHECK(save != nil && [save.accessibilityRole isEqualToString:NSAccessibilityButtonRole]);
        CHECK(secure != nil && [secure.accessibilitySubrole isEqualToString:NSAccessibilitySecureTextFieldSubrole]);
        CHECK([secure.accessibilityValue isEqual:@""]);
        CHECK(find(view, @"never-expose-this-label") == nil);
        CHECK(find(view, @"never-expose-this-password") == nil);
        CHECK(find(view, @"Hidden child") == nil);
        NSAccessibilityElement *card = find(view, @"Open the album");
        NSAccessibilityElement *volume = find(view, @"Volume");
        CHECK([volume.accessibilityRole isEqualToString:NSAccessibilitySliderRole]);
        CHECK([volume.accessibilityValue isEqual:@"40%"]);
        CHECK(card != nil && [card.accessibilityRole isEqualToString:NSAccessibilityButtonRole]);
        CHECK(disabled != nil && !disabled.accessibilityEnabled);
        CHECK(![disabled accessibilityPerformPress]);
        /* Only what answers a press offers one. */
        CHECK([save isAccessibilitySelectorAllowed:@selector(accessibilityPerformPress)]);
        CHECK(![disabled isAccessibilitySelectorAllowed:@selector(accessibilityPerformPress)]);
        CHECK(![volume isAccessibilitySelectorAllowed:@selector(accessibilityPerformPress)]);
        CHECK([volume isAccessibilitySelectorAllowed:@selector(accessibilityPerformIncrement)]);
        CHECK(![save isAccessibilitySelectorAllowed:@selector(accessibilityPerformIncrement)]);
        CHECK(![secure isAccessibilitySelectorAllowed:@selector(setAccessibilityValue:)]);

        NSRect frame = save.accessibilityFrame;
        NSPoint origin = native.frame.origin;
        [native setFrameOrigin:NSMakePoint(origin.x + 73, origin.y + 41)];
        render(app, NO, NO, NO);
        NSAccessibilityElement *moved = find(view, @"Save changes");
        CHECK(moved == save);
        CHECK(fabs(moved.accessibilityFrame.origin.x - frame.origin.x - 73) < 0.1);
        CHECK(fabs(moved.accessibilityFrame.origin.y - frame.origin.y - 41) < 0.1);

        render(app, YES, NO, NO);
        CHECK(find(view, @"Save changes") == save); /* keyed identity survives slot changes */

        /* An element keeps its attributes between frames, so each kind of change must reach it. */
        saveLabel = "Saved";
        insertedText = "Updated text";
        volumeText = "45%";
        saveDisabled = true;
        SDL_Delay(110);
        render(app, YES, NO, NO);
        CHECK(find(view, @"Save changes") == nil);
        CHECK(find(view, @"Saved") == save && !save.accessibilityEnabled);
        CHECK([find(view, @"Updated text").accessibilityValue isEqual:@"Updated text"]);
        CHECK(![find(view, @"Updated text") isAccessibilitySelectorAllowed:@selector(accessibilityPerformPress)]);
        CHECK([find(view, @"Volume").accessibilityValue isEqual:@"45%"]);
        CHECK(find(view, @"Updated text").accessibilityParent == view);
        saveLabel = "Save changes";
        saveDisabled = false;
        SDL_Delay(110);
        render(app, YES, NO, NO);
        CHECK(find(view, @"Save changes") == save && save.accessibilityEnabled);

        [save setAccessibilityFocused:YES];
        CHECK(kui_focused(app) == saveNode);
        CHECK([save accessibilityPerformPress]);
        int posted = 0;
        while (kui_event_poll(app, 1.0))
            if (kui_event_is(app, KUI_EVENT_POINTER_UP) && kui_event_msg(app) == 9) posted++;
        CHECK(posted == 1);

        render(app, YES, YES, YES);
        CHECK(find(view, @"Save changes") == nil);
        CHECK(find(view, @"Secure field") == nil);
        NSAccessibilityElement *confirm = find(view, @"Confirm action");
        CHECK(confirm != nil);
        CHECK(![save accessibilityPerformPress]); /* externally retained, now outside modal */
        CHECK(kui_focus_scope_pop(app));
        render(app, YES, NO, NO);
        CHECK(![confirm accessibilityPerformPress]); /* removed element cannot post */
        NSAccessibilityElement *restored = find(view, @"Save changes");
        CHECK(restored != nil && restored.accessibilityFocused);
        kui_app_destroy(app);
        CHECK(![restored accessibilityPerformPress]);
    }
    if (!failures) puts("accessibility tests passed: secure values, scopes, state, identity, screen bounds and actions");
    return failures ? 1 : 0;
}
