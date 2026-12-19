/* Prints the window number of the first on-screen normal window that a process
 * owns, for `screencapture -l`. Usage: window_id <pid>.
 * Window numbers come from CoreGraphics and need no capture permission. */
#include <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
#include <stdlib.h>

static int int_value(CFDictionaryRef info, CFStringRef key, int *out) {
    CFNumberRef value = CFDictionaryGetValue(info, key);
    return value != NULL && CFNumberGetValue(value, kCFNumberIntType, out);
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: window_id <pid>\n");
        return 2;
    }
    int pid = atoi(argv[1]);
    CFArrayRef windows = CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
    if (windows == NULL) return 1;
    int status = 1;
    for (CFIndex i = 0; i < CFArrayGetCount(windows) && status != 0; i++) {
        CFDictionaryRef info = CFArrayGetValueAtIndex(windows, i);
        int owner = -1, layer = -1, number = 0;
        if (int_value(info, kCGWindowOwnerPID, &owner) && owner == pid &&
            int_value(info, kCGWindowLayer, &layer) && layer == 0 &&
            int_value(info, kCGWindowNumber, &number)) {
            printf("%d\n", number);
            status = 0;
        }
    }
    CFRelease(windows);
    return status;
}
