/* Sharing, photos, location and notifications on macOS and iOS. */
#import <CoreLocation/CoreLocation.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <Network/Network.h>
#import <PDFKit/PDFKit.h>
#import <UserNotifications/UserNotifications.h>
#include "../internal.h"
#if defined(SDL_PLATFORM_IOS)
#import <PhotosUI/PhotosUI.h>
#import <QuickLook/QuickLook.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
__asm__(".linker_option \"-framework\", \"PhotosUI\"");
__asm__(".linker_option \"-framework\", \"QuickLook\"");
__asm__(".linker_option \"-framework\", \"UIKit\"");
__asm__(".linker_option \"-framework\", \"UniformTypeIdentifiers\"");
#else
#import <AppKit/AppKit.h>
#endif
__asm__(".linker_option \"-framework\", \"CoreLocation\"");
__asm__(".linker_option \"-framework\", \"ImageIO\"");
__asm__(".linker_option \"-framework\", \"Network\"");
__asm__(".linker_option \"-framework\", \"PDFKit\"");
__asm__(".linker_option \"-framework\", \"UserNotifications\"");

bool kui_system_pdf_text(const char *from, const char *to) {
    @autoreleasepool {
        PDFDocument *document = [[PDFDocument alloc] initWithURL:[NSURL fileURLWithPath:@(from)]];
        if (document == nil || document.isLocked) return false;
        NSMutableString *words = [NSMutableString string];
        for (NSUInteger i = 0; i < document.pageCount; i++) {
            @autoreleasepool {
                [words appendString:[document pageAtIndex:i].string ?: @""];
                [words appendString:@"\f"];
            }
        }
        return [words writeToFile:@(to) atomically:YES encoding:NSUTF8StringEncoding error:nil];
    }
}

int kui_system_pdf_page(const char *from, int page, const char *to, int longest) {
    @autoreleasepool {
        PDFDocument *document = [[PDFDocument alloc] initWithURL:[NSURL fileURLWithPath:@(from)]];
        if (document == nil || document.isLocked || (NSUInteger)page >= document.pageCount) return 0;
        PDFPage *drawn = [document pageAtIndex:(NSUInteger)page];
        CGSize size = [drawn boundsForBox:kPDFDisplayBoxCropBox].size;
        /* A page that lies on its side is drawn upright. */
        if (drawn.rotation % 180 != 0) size = CGSizeMake(size.height, size.width);
        if (!(size.width > 0.0 && size.height > 0.0)) return 0;
        double scale = longest / fmax(size.width, size.height);
        size_t width = (size_t)fmax(1.0, round(size.width * scale)), height = (size_t)fmax(1.0, round(size.height * scale));
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef context = CGBitmapContextCreate(NULL, width, height, 8, 0, space, (CGBitmapInfo)kCGImageAlphaNoneSkipLast);
        CGColorSpaceRelease(space);
        if (context == NULL) return 0;
        CGContextSetRGBFillColor(context, 1.0, 1.0, 1.0, 1.0);
        CGContextFillRect(context, CGRectMake(0, 0, width, height));
        CGContextScaleCTM(context, width / size.width, height / size.height);
        [drawn drawWithBox:kPDFDisplayBoxCropBox toContext:context];
        CGImageRef image = CGBitmapContextCreateImage(context);
        CGContextRelease(context);
        CGImageDestinationRef file = CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:@(to)], CFSTR("public.png"), 1, NULL);
        bool written = false;
        if (file != NULL && image != NULL) {
            CGImageDestinationAddImage(file, image, NULL);
            written = CGImageDestinationFinalize(file);
        }
        if (file != NULL) CFRelease(file);
        CGImageRelease(image);
        return written ? (int)document.pageCount : 0;
    }
}

double kui_system_text_scale(void) {
#if defined(SDL_PLATFORM_IOS)
    return [UIFontMetrics.defaultMetrics scaledValueForValue:100.0] / 100.0;
#else
    return 1.0;
#endif
}

/* The system tells of a change by itself, so this costs nothing while the network stays as it is. */
int kui_system_network(KuiApp app) {
    static _Atomic int state;
    static nw_path_monitor_t monitor;
    if (monitor != nil) return state;
    dispatch_semaphore_t first = dispatch_semaphore_create(0);
    monitor = nw_path_monitor_create();
    nw_path_monitor_set_queue(monitor, dispatch_queue_create("kestrel-ui.network", DISPATCH_QUEUE_SERIAL));
    nw_path_monitor_set_update_handler(monitor, ^(nw_path_t path) {
        int now = nw_path_get_status(path) == nw_path_status_unsatisfied ? KUI_NETWORK_NONE
                  : nw_path_is_expensive(path) || nw_path_is_constrained(path) ? KUI_NETWORK_METERED
                                                                               : KUI_NETWORK_FREE;
        int before = state;
        state = now;
        dispatch_semaphore_signal(first);
        if (before != now && before != KUI_NETWORK_UNKNOWN) kui_app_post_answer(app);
    });
    nw_path_monitor_start(monitor);
    /* The first state is there at once, and an app that starts offline says so in its first frame. */
    dispatch_semaphore_wait(first, dispatch_time(DISPATCH_TIME_NOW, 50 * NSEC_PER_MSEC));
    return state;
}

/* The app a tap on a notification goes to. A tap that starts the app comes before there is one, and its
 * link waits until the app listens. */
static KuiApp g_notified;
static _Atomic bool g_refused;

@interface KuiNotifications : NSObject <UNUserNotificationCenterDelegate>
@end

@implementation KuiNotifications
/* Without this the system stays quiet while the app is in front. */
- (void)userNotificationCenter:(__unused UNUserNotificationCenter *)center
       willPresentNotification:(__unused UNNotification *)notification
         withCompletionHandler:(void (^)(UNNotificationPresentationOptions options))done {
    done(UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionList | UNNotificationPresentationOptionSound);
}
- (void)userNotificationCenter:(__unused UNUserNotificationCenter *)center
    didReceiveNotificationResponse:(UNNotificationResponse *)response
             withCompletionHandler:(void (^)(void))done {
    NSString *link = response.notification.request.content.userInfo[@"link"];
    if ([response.actionIdentifier isEqualToString:UNNotificationDefaultActionIdentifier])
        kui_open_push(g_notified, [link isKindOfClass:NSString.class] ? link.UTF8String : "");
    done();
}
/* The system asks for the delegate before the launch ends, which is long before the first window. */
+ (void)load {
#if defined(SDL_PLATFORM_IOS)
    NSNotificationName starting = UIApplicationDidFinishLaunchingNotification;
#else
    NSNotificationName starting = NSApplicationWillFinishLaunchingNotification;
#endif
    [NSNotificationCenter.defaultCenter addObserverForName:starting object:nil queue:nil usingBlock:^(__unused NSNotification *note) {
        static KuiNotifications *mine;
        if (NSBundle.mainBundle.bundleIdentifier == nil) return;
        UNUserNotificationCenter *center = UNUserNotificationCenter.currentNotificationCenter;
        if (center.delegate != nil) return; /* the app's own Swift code took it */
        mine = [KuiNotifications new];
        center.delegate = mine;
    }];
}
@end

/* The system ends a program that asks for its notifications without being in an app bundle. */
static UNUserNotificationCenter *notifications(KuiAppRec *app) {
    if (NSBundle.mainBundle.bundleIdentifier != nil) return UNUserNotificationCenter.currentNotificationCenter;
    kui_system_error(app, "notifications need the packaged app");
    return nil;
}

bool kui_system_notify(KuiAppRec *app, const KuiNotice *notice) {
    UNUserNotificationCenter *center = notifications(app);
    if (center == nil) return false;
    g_notified = app->handle;
    UNMutableNotificationContent *content = [UNMutableNotificationContent new];
    content.title = [NSString stringWithUTF8String:notice->title];
    content.body = [NSString stringWithUTF8String:notice->body];
    content.userInfo = @{@"link" : [NSString stringWithUTF8String:notice->link]};
    content.sound = UNNotificationSound.defaultSound;
    double wait = notice->at > 0 ? notice->at - NSDate.date.timeIntervalSince1970 : 0;
    UNNotificationTrigger *trigger = wait > 0 ? [UNTimeIntervalNotificationTrigger triggerWithTimeInterval:wait repeats:NO] : nil;
    if (notice->days != 0) {
        NSCalendarUnit parts = NSCalendarUnitHour | NSCalendarUnitMinute | NSCalendarUnitSecond | (notice->days == 7 ? NSCalendarUnitWeekday : 0);
        NSCalendar *calendar = [NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
        NSDateComponents *moment = [calendar components:parts fromDate:[NSDate dateWithTimeIntervalSince1970:notice->at]];
        trigger = [UNCalendarNotificationTrigger triggerWithDateMatchingComponents:moment repeats:YES];
    }
    UNNotificationRequest *request = [UNNotificationRequest requestWithIdentifier:[NSString stringWithUTF8String:notice->key]
                                                                          content:content
                                                                          trigger:trigger];
    /* The system asks the person once and remembers the answer, which comes later. So the call after a
     * refusal is the first that can report it. */
    [center requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionSound
                          completionHandler:^(BOOL granted, __unused NSError *error) {
        g_refused = !granted;
        if (granted) [center addNotificationRequest:request withCompletionHandler:nil];
    }];
    if (g_refused) kui_system_error(app, "notifications are turned off for this app in the system's settings");
    return !g_refused;
}

bool kui_system_notify_allowed(KuiAppRec *app, int id, bool ask) {
    UNUserNotificationCenter *center = notifications(app);
    if (center == nil) return false;
    KuiApp handle = app->handle;
    if (ask) {
        [center requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionSound
                              completionHandler:^(BOOL granted, __unused NSError *error) {
            g_refused = !granted;
            kui_answer_push(handle, id, KUI_ANSWER_GIVEN, granted ? "yes" : "no");
        }];
    } else {
        [center getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings *settings) {
            UNAuthorizationStatus status = settings.authorizationStatus;
            kui_answer_push(handle, id, KUI_ANSWER_GIVEN, status == UNAuthorizationStatusNotDetermined ? "open"
                                                          : status == UNAuthorizationStatusDenied      ? "no" : "yes");
        }];
    }
    return true;
}

bool kui_system_skip_backup(const char *path) {
    @autoreleasepool {
        NSString *name = path != NULL ? [NSString stringWithUTF8String:path] : nil;
        return name.length > 0 && [[NSURL fileURLWithPath:name] setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil];
    }
}

bool kui_system_notify_cancel(KuiAppRec *app, const char *key) {
    UNUserNotificationCenter *center = notifications(app);
    if (center == nil) return false;
    NSArray<NSString *> *keys = @[ [NSString stringWithUTF8String:key] ];
    [center removePendingNotificationRequestsWithIdentifiers:keys];
    [center removeDeliveredNotificationsWithIdentifiers:keys];
    return true;
}

bool kui_system_region(char *text, size_t size) {
    @autoreleasepool {
        NSLocale *locale = NSLocale.autoupdatingCurrentLocale;
        /* "j" becomes the hours that the person chose, with an "a" for the half of the day. */
        NSString *hours = [NSDateFormatter dateFormatFromTemplate:@"j" options:0 locale:locale];
        SDL_snprintf(text, size, "%s %d %d", locale.countryCode.UTF8String ?: "", ((int)NSCalendar.autoupdatingCurrentCalendar.firstWeekday + 5) % 7,
                     [hours containsString:@"a"] ? 12 : 24);
    }
    return true;
}

/* The text, as a link when all of it is one, and then the files. */
static NSArray *shared_items(const char *text, const char *files) {
    NSMutableArray *items = [NSMutableArray array];
    NSString *words = [NSString stringWithUTF8String:text];
    if (words.length > 0) {
        NSURL *link = [words hasPrefix:@"https://"] || [words hasPrefix:@"http://"] ? [NSURL URLWithString:words] : nil;
        [items addObject:link != nil ? link : words];
    }
    for (NSString *path in [[NSString stringWithUTF8String:files] componentsSeparatedByString:@"\n"])
        if (path.length > 0) [items addObject:[NSURL fileURLWithPath:path]];
    return items;
}

/* One question at a time: a second one that comes before the answer gets the same place. */
@interface KuiLocator : NSObject <CLLocationManagerDelegate>
@property(nonatomic, strong) CLLocationManager *manager;
@property(nonatomic, strong) NSMutableArray<NSNumber *> *waiting;
@property(nonatomic) KuiApp app;
@end

@implementation KuiLocator
- (void)fail:(NSString *)why {
    NSArray<NSNumber *> *ids = [self.waiting copy];
    [self.waiting removeAllObjects];
    for (NSNumber *each in ids) kui_answer_push(self.app, each.intValue, KUI_ANSWER_FAILED, why.UTF8String);
}
- (void)begin {
    switch (self.manager.authorizationStatus) {
    case kCLAuthorizationStatusNotDetermined: [self.manager requestWhenInUseAuthorization]; break;
    case kCLAuthorizationStatusDenied:
    case kCLAuthorizationStatusRestricted:
        [self fail:@"Location is turned off for this app in the system's settings."];
        break;
    default: [self.manager requestLocation]; break;
    }
}
- (void)locationManagerDidChangeAuthorization:(CLLocationManager *)manager {
    if (self.waiting.count > 0 && manager.authorizationStatus != kCLAuthorizationStatusNotDetermined) [self begin];
}
- (void)locationManager:(__unused CLLocationManager *)manager didUpdateLocations:(NSArray<CLLocation *> *)places {
    CLLocation *place = places.lastObject;
    if (place == nil) return;
    NSArray<NSNumber *> *ids = [self.waiting copy];
    [self.waiting removeAllObjects];
    for (NSNumber *each in ids)
        kui_answer_place(self.app, each.intValue, place.coordinate.latitude, place.coordinate.longitude, place.horizontalAccuracy);
}
- (void)locationManager:(__unused CLLocationManager *)manager didFailWithError:(NSError *)error {
    /* The system asks again by itself after this one. */
    if (error.code == kCLErrorLocationUnknown && [error.domain isEqualToString:kCLErrorDomain]) return;
    [self fail:error.localizedDescription];
}
@end

bool kui_system_locate(KuiAppRec *app, int id) {
    static KuiLocator *locator;
    /* The system answers a packaged app that gives no reason with silence. */
    NSBundle *bundle = NSBundle.mainBundle;
#if defined(SDL_PLATFORM_IOS)
    NSString *reason = @"NSLocationWhenInUseUsageDescription";
#else
    NSString *reason = @"NSLocationUsageDescription";
#endif
    if (bundle.bundleIdentifier != nil && [bundle objectForInfoDictionaryKey:reason] == nil) {
        kui_system_error(app, "Package the app with a reason for using the location, in APP_LOCATION");
        return false;
    }
    if (locator == nil) {
        locator = [KuiLocator new];
        locator.waiting = [NSMutableArray array];
        locator.manager = [CLLocationManager new];
        locator.manager.desiredAccuracy = kCLLocationAccuracyHundredMeters;
        locator.manager.delegate = locator;
    }
    locator.app = app->handle;
    [locator.waiting addObject:@(id)];
    if (locator.waiting.count == 1) [locator begin];
    return true;
}

#if defined(SDL_PLATFORM_IOS)

bool kui_system_copy_image(KuiAppRec *app, const char *path) {
    (void)app;
    UIImage *image = [UIImage imageWithContentsOfFile:@(path)];
    if (image == nil) return false;
    UIPasteboard.generalPasteboard.image = image;
    return true;
}

bool kui_system_paste_image(KuiAppRec *app, const char *path) {
    (void)app;
    UIPasteboard *board = UIPasteboard.generalPasteboard;
    UIImage *image = board.hasImages ? board.image : nil;
    if (image == nil) return false;
    /* A PNG has no place for the turn of a photo, so the pixels turn. */
    if (image.imageOrientation != UIImageOrientationUp) {
        UIGraphicsImageRendererFormat *format = [UIGraphicsImageRendererFormat preferredFormat];
        format.scale = image.scale;
        UIImage *turned = image;
        image = [[[UIGraphicsImageRenderer alloc] initWithSize:turned.size format:format]
            imageWithActions:^(UIGraphicsImageRendererContext *context) {
                (void)context;
                [turned drawInRect:CGRectMake(0, 0, turned.size.width, turned.size.height)];
            }];
    }
    NSData *png = UIImagePNGRepresentation(image);
    return png != nil && kui_clipboard_save(path, png.bytes, png.length);
}

static UIViewController *presenter(KuiAppRec *app) {
    if (app->window == NULL) return nil;
    UIWindow *window = (__bridge UIWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    UIViewController *controller = window.rootViewController;
    while (controller.presentedViewController != nil) controller = controller.presentedViewController;
    return controller;
}

bool kui_system_share(KuiAppRec *app, const char *text, const char *files) {
    UIViewController *host = presenter(app);
    if (host == nil) return false;
    UIActivityViewController *sheet = [[UIActivityViewController alloc] initWithActivityItems:shared_items(text, files)
                                                                        applicationActivities:nil];
    /* An iPad shows it as a bubble that points at the last touch. */
    sheet.popoverPresentationController.sourceView = host.view;
    sheet.popoverPresentationController.sourceRect = CGRectMake(app->pointer_x, app->pointer_y, 1, 1);
    [host presentViewController:sheet animated:YES completion:nil];
    return true;
}

bool kui_system_print(KuiAppRec *app, const KuiPrintJob *job) {
    UIViewController *host = presenter(app);
    NSData *file = [NSData dataWithBytes:job->pdf length:job->size];
    if (host == nil || ![UIPrintInteractionController canPrintData:file]) return false;
    UIPrintInteractionController *printer = UIPrintInteractionController.sharedPrintController;
    UIPrintInfo *info = [UIPrintInfo printInfo];
    info.jobName = [NSString stringWithUTF8String:job->title];
    info.outputType = UIPrintInfoOutputGeneral;
    printer.printInfo = info;
    printer.printingItem = file;
    if (UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad)
        return [printer presentFromRect:CGRectMake(app->pointer_x, app->pointer_y, 1, 1) inView:host.view animated:YES
                      completionHandler:nil];
    return [printer presentAnimated:YES completionHandler:nil];
}

/* The system's picker runs outside the app, so it needs no permission. The app gets copies. */
@interface KuiPhotos : NSObject <PHPickerViewControllerDelegate, UIAdaptivePresentationControllerDelegate>
@property(nonatomic) KuiApp app;
@property(nonatomic) int question;
@end

static KuiPhotos *g_photos;

@implementation KuiPhotos
- (void)presentationControllerDidDismiss:(__unused UIPresentationController *)controller {
    kui_answer_push(self.app, self.question, KUI_ANSWER_CLOSED, "");
}
- (void)picker:(PHPickerViewController *)picker didFinishPicking:(NSArray<PHPickerResult *> *)results {
    [picker dismissViewControllerAnimated:YES completion:nil];
    KuiApp app = self.app;
    int question = self.question;
    if (results.count == 0) {
        kui_answer_push(app, question, KUI_ANSWER_CLOSED, "");
        return;
    }
    NSURL *folder = [NSURL fileURLWithPath:[NSTemporaryDirectory()
        stringByAppendingPathComponent:[@"photos-" stringByAppendingString:NSUUID.UUID.UUIDString]]];
    [NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:nil];
    NSMutableDictionary<NSNumber *, NSString *> *paths = [NSMutableDictionary dictionary];
    dispatch_group_t group = dispatch_group_create();
    __block NSString *problem = nil;
    [results enumerateObjectsUsingBlock:^(PHPickerResult *result, NSUInteger index, __unused BOOL *stop) {
        dispatch_group_enter(group);
        [result.itemProvider loadFileRepresentationForTypeIdentifier:@"public.image"
                                                   completionHandler:^(NSURL *file, NSError *error) {
            /* The file goes away when this block ends. */
            NSError *failed = error;
            NSURL *kept = nil;
            if (file != nil) {
                kept = [folder URLByAppendingPathComponent:[NSString stringWithFormat:@"%lu-%@", (unsigned long)index + 1,
                                                                                      file.lastPathComponent]];
                if (![NSFileManager.defaultManager copyItemAtURL:file toURL:kept error:&failed]) kept = nil;
            }
            @synchronized(paths) {
                if (kept != nil) paths[@(index)] = kept.path;
                else if (problem == nil) problem = failed.localizedDescription;
            }
            dispatch_group_leave(group);
        }];
    }];
    dispatch_group_notify(group, dispatch_get_main_queue(), ^{
        NSMutableArray<NSString *> *lines = [NSMutableArray array];
        for (NSNumber *index in [paths.allKeys sortedArrayUsingSelector:@selector(compare:)]) [lines addObject:paths[index]];
        if (lines.count == 0)
            kui_answer_push(app, question, KUI_ANSWER_FAILED, (problem ?: @"The photos could not be read.").UTF8String);
        else kui_answer_push(app, question, KUI_ANSWER_GIVEN, [lines componentsJoinedByString:@"\n"].UTF8String);
    });
}
@end

bool kui_system_photos(KuiAppRec *app, int id, int limit) {
    UIViewController *host = presenter(app);
    if (host == nil) return false;
    PHPickerConfiguration *configuration = [PHPickerConfiguration new];
    configuration.selectionLimit = limit;
    configuration.filter = PHPickerFilter.imagesFilter;
    if (@available(iOS 15.0, *)) configuration.selection = PHPickerConfigurationSelectionOrdered;
    PHPickerViewController *picker = [[PHPickerViewController alloc] initWithConfiguration:configuration];
    g_photos = [KuiPhotos new];
    g_photos.app = app->handle;
    g_photos.question = id;
    picker.delegate = g_photos;
    [host presentViewController:picker animated:YES completion:nil];
    picker.presentationController.delegate = g_photos;
    return true;
}

/* The picker for documents, from the device and from the cloud. The system copies them for the app. */
@interface KuiFiles : NSObject <UIDocumentPickerDelegate>
@property(nonatomic) KuiApp app;
@property(nonatomic) int question;
@property(nonatomic) int limit;
@end

static KuiFiles *g_files;

@implementation KuiFiles
- (void)documentPickerWasCancelled:(__unused UIDocumentPickerViewController *)picker {
    kui_answer_push(self.app, self.question, KUI_ANSWER_CLOSED, "");
}
- (void)documentPicker:(__unused UIDocumentPickerViewController *)picker didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    NSMutableArray<NSString *> *lines = [NSMutableArray array];
    for (NSURL *url in urls) {
        /* The answer has one path a line, and a name may hold a line break. */
        if ((int)lines.count < self.limit && ![url.path containsString:@"\n"]) [lines addObject:url.path];
    }
    if (lines.count == 0) kui_answer_push(self.app, self.question, KUI_ANSWER_FAILED, "The files could not be read.");
    else kui_answer_push(self.app, self.question, KUI_ANSWER_GIVEN, [lines componentsJoinedByString:@"\n"].UTF8String);
}
@end

bool kui_system_files(KuiAppRec *app, int id, const char *extensions, int limit) {
    UIViewController *host = presenter(app);
    if (host == nil) return false;
    NSMutableArray<UTType *> *types = [NSMutableArray array];
    for (NSString *extension in [@(extensions) componentsSeparatedByString:@";"]) {
        UTType *type = extension.length > 0 ? [UTType typeWithFilenameExtension:extension] : nil;
        if (type != nil) [types addObject:type];
    }
    if (types.count == 0) [types addObject:UTTypeItem];
    UIDocumentPickerViewController *picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:types asCopy:YES];
    picker.allowsMultipleSelection = limit > 1;
    g_files = [KuiFiles new];
    g_files.app = app->handle;
    g_files.question = id;
    g_files.limit = limit;
    picker.delegate = g_files;
    [host presentViewController:picker animated:YES completion:nil];
    return true;
}

/* A folder stays outside the app, which may read it only for now, so the app gets a copy. */
@interface KuiFolder : KuiFiles
@end

static KuiFolder *g_folder;

@implementation KuiFolder
- (void)documentPicker:(__unused UIDocumentPickerViewController *)picker didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    NSURL *folder = urls.firstObject;
    KuiApp app = self.app;
    int question = self.question;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        bool opened = [folder startAccessingSecurityScopedResource];
        NSURL *parent = [NSURL fileURLWithPath:[NSTemporaryDirectory()
            stringByAppendingPathComponent:[@"folder-" stringByAppendingString:NSUUID.UUID.UUIDString]]];
        NSURL *copy = [parent URLByAppendingPathComponent:folder.lastPathComponent ?: @"folder"];
        [NSFileManager.defaultManager createDirectoryAtURL:parent withIntermediateDirectories:YES attributes:nil error:nil];
        __block NSError *problem = nil;
        __block bool copied = false;
        NSError *refused = nil;
        /* The coordinator first fetches what is only in iCloud. */
        [[[NSFileCoordinator alloc] initWithFilePresenter:nil]
            coordinateReadingItemAtURL:folder options:0 error:&refused byAccessor:^(NSURL *from) {
                NSError *failed = nil;
                copied = [NSFileManager.defaultManager copyItemAtURL:from toURL:copy error:&failed];
                problem = failed;
            }];
        if (opened) [folder stopAccessingSecurityScopedResource];
        if (copied) kui_answer_push(app, question, KUI_ANSWER_GIVEN, copy.path.UTF8String);
        else
            kui_answer_push(app, question, KUI_ANSWER_FAILED,
                            ((refused ?: problem).localizedDescription ?: @"The folder could not be read.").UTF8String);
    });
}
@end

bool kui_system_folder(KuiAppRec *app, int id) {
    UIViewController *host = presenter(app);
    if (host == nil) return false;
    UIDocumentPickerViewController *picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeFolder]];
    g_folder = [KuiFolder new];
    g_folder.app = app->handle;
    g_folder.question = id;
    picker.delegate = g_folder;
    [host presentViewController:picker animated:YES completion:nil];
    return true;
}

@interface KuiPreview : NSObject <QLPreviewControllerDataSource>
@property(nonatomic) NSURL *file;
@end

static KuiPreview *g_preview;

@implementation KuiPreview
- (NSInteger)numberOfPreviewItemsInPreviewController:(__unused QLPreviewController *)controller { return 1; }
- (id<QLPreviewItem>)previewController:(__unused QLPreviewController *)controller previewItemAtIndex:(__unused NSInteger)index {
    return self.file;
}
@end

bool kui_system_preview(KuiAppRec *app, const char *path) {
    UIViewController *host = presenter(app);
    NSURL *file = [NSURL fileURLWithPath:@(path)];
    if (host == nil || ![QLPreviewController canPreviewItem:file]) return false;
    g_preview = [KuiPreview new];
    g_preview.file = file;
    QLPreviewController *shown = [QLPreviewController new];
    shown.dataSource = g_preview;
    [host presentViewController:shown animated:YES completion:nil];
    return true;
}

@interface KuiSaver : NSObject <UIDocumentPickerDelegate>
@property(nonatomic) KuiApp app;
@property(nonatomic) int question;
@property(nonatomic, copy) NSString *path;
@end

static KuiSaver *g_saver;

@implementation KuiSaver
- (void)documentPickerWasCancelled:(__unused UIDocumentPickerViewController *)picker {
    kui_save_finish(self.app, self.question, self.path.UTF8String, KUI_ANSWER_CLOSED, "");
}
- (void)documentPicker:(__unused UIDocumentPickerViewController *)picker
    didPickDocumentsAtURLs:(__unused NSArray<NSURL *> *)urls {
    kui_save_finish(self.app, self.question, self.path.UTF8String, KUI_ANSWER_GIVEN, "yes");
}
@end

bool kui_system_save(KuiAppRec *app, int id, const char *path) {
    UIViewController *host = presenter(app);
    if (host == nil) return false;
    UIDocumentPickerViewController *picker =
        [[UIDocumentPickerViewController alloc] initForExportingURLs:@[[NSURL fileURLWithPath:@(path)]] asCopy:YES];
    g_saver = [KuiSaver new];
    g_saver.app = app->handle;
    g_saver.question = id;
    g_saver.path = @(path);
    picker.delegate = g_saver;
    [host presentViewController:picker animated:YES completion:nil];
    return true;
}

#else

bool kui_system_preview(KuiAppRec *app, const char *path) {
    (void)app;
    return [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:@(path)]];
}

bool kui_system_share(KuiAppRec *app, const char *text, const char *files) {
    NSWindow *window = app->window == NULL ? nil : (__bridge NSWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
    NSView *view = window.contentView;
    if (view == nil) return false;
    NSSharingServicePicker *picker = [[NSSharingServicePicker alloc] initWithItems:shared_items(text, files)];
    /* Beside the pointer, or in the middle when the keyboard asked. */
    NSPoint at = [view convertPoint:window.mouseLocationOutsideOfEventStream fromView:nil];
    if (!NSPointInRect(at, view.bounds)) at = NSMakePoint(NSMidX(view.bounds), NSMidY(view.bounds));
    [picker showRelativeToRect:NSMakeRect(at.x, at.y, 1, 1) ofView:view preferredEdge:NSRectEdgeMinY];
    return true;
}

bool kui_system_print(KuiAppRec *app, const KuiPrintJob *job) {
    NSWindow *window = app->window == NULL ? nil : (__bridge NSWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
    PDFDocument *document = [[PDFDocument alloc] initWithData:[NSData dataWithBytes:job->pdf length:job->size]];
    if (window == nil || document.pageCount == 0) return false;
    NSPrintInfo *info = [NSPrintInfo.sharedPrintInfo copy];
    /* The pages have margins of their own, and the first one says how the paper lies. */
    info.topMargin = info.bottomMargin = info.leftMargin = info.rightMargin = 0;
    info.horizontallyCentered = info.verticallyCentered = YES;
    NSSize paper = [[document pageAtIndex:0] boundsForBox:kPDFDisplayBoxMediaBox].size;
    info.paperSize = paper;
    info.orientation = paper.width > paper.height ? NSPaperOrientationLandscape : NSPaperOrientationPortrait;
    NSPrintOperation *print = [document printOperationForPrintInfo:info scalingMode:kPDFPrintPageScaleDownToFit autoRotate:YES];
    if (print == nil) return false;
    print.jobTitle = [NSString stringWithUTF8String:job->title];
    print.printPanel.options |= NSPrintPanelShowsPaperSize | NSPrintPanelShowsOrientation;
    /* The dialog hangs on the window, and the app goes on behind it. */
    [print runOperationModalForWindow:window delegate:nil didRunSelector:NULL contextInfo:NULL];
    return true;
}

static NSData *png_of(NSImage *image) {
    NSData *tiff = image.TIFFRepresentation;
    return [tiff != nil ? [NSBitmapImageRep imageRepWithData:tiff] : nil representationUsingType:NSBitmapImageFileTypePNG
                                                                                     properties:@{}];
}

/* SDL hands the picture over when somebody pastes, which is too late once this app has quit. */
bool kui_system_copy_image(KuiAppRec *app, const char *path) {
    (void)app;
    NSData *file = [NSData dataWithContentsOfFile:@(path)];
    bool ready = file.length > 8 && memcmp(file.bytes, "\x89PNG\r\n\x1a\n", 8) == 0;
    NSData *png = ready ? file : file != nil ? png_of([[NSImage alloc] initWithData:file]) : nil;
    if (png == nil) return false;
    NSPasteboard *board = NSPasteboard.generalPasteboard;
    [board clearContents];
    return [board setData:png forType:NSPasteboardTypePNG];
}

/* Many Mac apps copy a TIFF, a PDF or the file itself, which AppKit reads and SDL does not. */
bool kui_system_paste_image(KuiAppRec *app, const char *path) {
    (void)app;
    NSPasteboard *board = NSPasteboard.generalPasteboard;
    NSData *png = [board dataForType:NSPasteboardTypePNG];
    if (png == nil && [NSImage canInitWithPasteboard:board]) png = png_of([[NSImage alloc] initWithPasteboard:board]);
    return png != nil && kui_clipboard_save(path, png.bytes, png.length);
}

#endif
