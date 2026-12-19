#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#include "../internal.h"
void kui_platform_tooltip(KuiAppRec *app, const char *text) { (void)app; (void)text; }
#else
#import <Cocoa/Cocoa.h>
#import <SDL3/SDL.h>

__asm__(".linker_option \"-framework\", \"AppKit\"");

#include "../internal.h"

void kui_platform_tooltip(KuiAppRec *app, const char *text) {
    if (app == NULL || app->headless || app->window == NULL) return;
    SDL_PropertiesID properties = SDL_GetWindowProperties(app->window);
    NSWindow *window = (__bridge NSWindow *)SDL_GetPointerProperty(
        properties, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
    if (window == nil) return;
    NSString *value = text != NULL && text[0] != '\0'
                          ? [NSString stringWithUTF8String:text] : nil;
    window.contentView.toolTip = value;
}
#endif
