/* Presses a named button in a running macOS app through the accessibility API
 * and reports one static text value before and after the press.
 *
 * Usage: ax_press <pid> <button label> <text prefix> [gone]
 * Prints JSON. Without "gone", exits 0 only when AXPress succeeds and the text is
 * still present after the press. With "gone", exits 0 only when the text was present
 * before the press and has been removed after it.
 * The calling process needs Accessibility permission (AXIsProcessTrusted). */
#include <ApplicationServices/ApplicationServices.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_DEPTH 24

static CFTypeRef copy_attr(AXUIElementRef element, CFStringRef attribute) {
    CFTypeRef value = NULL;
    if (AXUIElementCopyAttributeValue(element, attribute, &value) != kAXErrorSuccess) return NULL;
    return value;
}

static void attr_utf8(AXUIElementRef element, CFStringRef attribute, char *out, size_t size) {
    out[0] = '\0';
    CFTypeRef value = copy_attr(element, attribute);
    if (value == NULL) return;
    if (CFGetTypeID(value) == CFStringGetTypeID())
        CFStringGetCString((CFStringRef)value, out, (CFIndex)size, kCFStringEncodingUTF8);
    CFRelease(value);
}

static AXUIElementRef find_button(AXUIElementRef element, const char *label, int depth) {
    if (depth > MAX_DEPTH) return NULL;
    char role[64], title[512], description[512];
    attr_utf8(element, kAXRoleAttribute, role, sizeof role);
    attr_utf8(element, kAXTitleAttribute, title, sizeof title);
    attr_utf8(element, kAXDescriptionAttribute, description, sizeof description);
    if (strcmp(role, "AXButton") == 0 &&
        (strcmp(title, label) == 0 || strcmp(description, label) == 0)) {
        CFRetain(element);
        return element;
    }
    CFArrayRef children = (CFArrayRef)copy_attr(element, kAXChildrenAttribute);
    if (children == NULL) return NULL;
    AXUIElementRef found = NULL;
    CFIndex count = CFArrayGetCount(children);
    for (CFIndex i = 0; i < count && found == NULL; i++) {
        found = find_button((AXUIElementRef)CFArrayGetValueAtIndex(children, i), label, depth + 1);
    }
    CFRelease(children);
    return found;
}

static int find_text(AXUIElementRef element, const char *prefix, char *out, size_t size, int depth) {
    if (depth > MAX_DEPTH) return 0;
    char role[64];
    attr_utf8(element, kAXRoleAttribute, role, sizeof role);
    if (strcmp(role, "AXStaticText") == 0) {
        char value[512];
        attr_utf8(element, kAXValueAttribute, value, sizeof value);
        if (value[0] == '\0') attr_utf8(element, kAXTitleAttribute, value, sizeof value);
        if (value[0] == '\0') attr_utf8(element, kAXDescriptionAttribute, value, sizeof value);
        if (strncmp(value, prefix, strlen(prefix)) == 0) {
            snprintf(out, size, "%s", value);
            return 1;
        }
    }
    CFArrayRef children = (CFArrayRef)copy_attr(element, kAXChildrenAttribute);
    if (children == NULL) return 0;
    int found = 0;
    CFIndex count = CFArrayGetCount(children);
    for (CFIndex i = 0; i < count && !found; i++) {
        found = find_text((AXUIElementRef)CFArrayGetValueAtIndex(children, i), prefix, out, size, depth + 1);
    }
    CFRelease(children);
    return found;
}

int main(int argc, char **argv) {
    if (argc != 4 && !(argc == 5 && strcmp(argv[4], "gone") == 0)) {
        fprintf(stderr, "usage: ax_press <pid> <button label> <text prefix> [gone]\n");
        return 2;
    }
    pid_t pid = (pid_t)atoi(argv[1]);
    const char *label = argv[2];
    const char *prefix = argv[3];
    int expect_gone = argc == 5;
    printf("{\"trusted\":%s", AXIsProcessTrusted() ? "true" : "false");
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    AXUIElementRef button = NULL;
    for (int attempt = 0; attempt < 150 && button == NULL; attempt++) {
        button = find_button(app, label, 0);
        if (button == NULL) usleep(100000);
    }
    if (button == NULL) {
        printf(",\"button_found\":false}\n");
        return 1;
    }
    char before[512] = "", after[512] = "";
    int before_found = find_text(app, prefix, before, sizeof before, 0);
    AXError error = AXUIElementPerformAction(button, kAXPressAction);
    usleep(600000);
    int after_found = find_text(app, prefix, after, sizeof after, 0);
    int text_ok = expect_gone ? before_found && !after_found : before_found && after_found;
    printf(",\"button_found\":true,\"press_error\":%d,\"expect\":\"%s\","
           "\"before_found\":%s,\"after_found\":%s,\"before\":\"%s\",\"after\":\"%s\"}\n",
           (int)error, expect_gone ? "gone" : "remains",
           before_found ? "true" : "false", after_found ? "true" : "false", before, after);
    return error == kAXErrorSuccess && text_ok ? 0 : 1;
}
