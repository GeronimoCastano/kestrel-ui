@import Carbon;
@import AppKit;
#include "kui/kui.h"
#include <stdatomic.h>

bool kui_isolated(void); /* db.c */

static NSData *result;
static int textResult(NSString *value) {
    result = [value dataUsingEncoding:NSUTF8StringEncoding];
    return (int)result.length;
}
int kui_mac_text_byte(int index) {
    if (index < 0 || (NSUInteger)index >= result.length) return 0;
    return ((const unsigned char *)result.bytes)[index];
}

int kui_mac_defaults_read(const char *key) {
    @autoreleasepool {
        result = nil;
        if (!key || !*key) return 0;
        if (kui_isolated()) {
            KuiDb store = kui_db_preferences();
            int length = kui_db_read_text(store, key);
            if (length <= 0) return 0;
            NSMutableData *text = [NSMutableData dataWithLength:(NSUInteger)length];
            for (int i = 0; i < length; i++) ((unsigned char *)text.mutableBytes)[i] = (unsigned char)kui_db_read_byte(store, i);
            result = text;
            return length;
        }
        id value = [NSUserDefaults.standardUserDefaults objectForKey:@(key)];
        if (!value || ![NSJSONSerialization isValidJSONObject:@[value]]) return 0;
        result = [NSJSONSerialization dataWithJSONObject:value options:NSJSONWritingFragmentsAllowed error:NULL];
        return (int)result.length;
    }
}
bool kui_mac_defaults_write(const char *key, const char *json) {
    @autoreleasepool {
        if (!key || !*key || !json) return false;
        if (kui_isolated()) return kui_db_put_text(kui_db_preferences(), key, json) == 0;
        id value = [NSJSONSerialization JSONObjectWithData:[@(json) dataUsingEncoding:NSUTF8StringEncoding]
            options:NSJSONReadingFragmentsAllowed error:NULL];
        if (!value || ![NSPropertyListSerialization propertyList:value isValidForFormat:NSPropertyListBinaryFormat_v1_0]) return false;
        [NSUserDefaults.standardUserDefaults setObject:value forKey:@(key)];
        return true;
    }
}

static NSArray *sources;
static id selected;
static NSString *titles;
static atomic_bool dirty;

static NSString *property(id source, CFStringRef key) {
    return source ? (__bridge NSString *)TISGetInputSourceProperty((__bridge TISInputSourceRef)source,key) : nil;
}

static void changed(CFNotificationCenterRef center, void *observer, CFStringRef name,
                    const void *object, CFDictionaryRef info) {
    (void)center; (void)observer; (void)name; (void)object; (void)info;
    atomic_store(&dirty, true);
}

bool kui_mac_layout_dirty(void) { return atomic_load(&dirty); }

static void discover(void) {
    NSDictionary *filter = @{(__bridge NSString *)kTISPropertyInputSourceType:
                              (__bridge NSString *)kTISTypeKeyboardLayout};
    NSArray *all = CFBridgingRelease(TISCreateInputSourceList((__bridge CFDictionaryRef)filter,true));
    NSMutableArray *layouts = [NSMutableArray array];
    for (id source in all) {
        if (TISGetInputSourceProperty((__bridge TISInputSourceRef)source,kTISPropertyUnicodeKeyLayoutData))
            [layouts addObject:source];
    }
    sources = [layouts sortedArrayUsingComparator:^NSComparisonResult(id a,id b) {
        return [property(a,kTISPropertyLocalizedName) localizedStandardCompare:property(b,kTISPropertyLocalizedName)];
    }];
    NSMutableArray *names = [NSMutableArray array];
    for (id source in sources) {
        NSString *title = property(source,kTISPropertyLocalizedName) ?: @"";
        if ([names containsObject:title])
            title = [title stringByAppendingFormat:@" (%@)",property(source,kTISPropertyInputSourceID)];
        [names addObject:title];
    }
    titles = [names componentsJoinedByString:@"\n"];
    CFNotificationCenterAddObserver(CFNotificationCenterGetDistributedCenter(), &dirty, changed,
        kTISNotifySelectedKeyboardInputSourceChanged, NULL, CFNotificationSuspensionBehaviorDeliverImmediately);
}

static NSString *legend(const UCKeyboardLayout *data, UInt16 key, UInt32 type) {
    if (!data) return @"";
    UniChar chars[16];
    UniCharCount length = 0;
    UInt32 state = 0;
    OSStatus status = UCKeyTranslate(data,key,kUCKeyActionDisplay,0,type,
        kUCKeyTranslateNoDeadKeysMask,&state,16,&length,chars);
    if (status || !length || chars[0] < 32) return @"";
    return [NSString stringWithCharacters:chars length:length].uppercaseString;
}

static NSString *character(const UCKeyboardLayout *data, UInt16 key, UInt32 modifiers, UInt32 type) {
    if (!data) return @"";
    UniChar chars[16];
    UniCharCount length = 0;
    UInt32 state = 0;
    OSStatus status = UCKeyTranslate(data,key,kUCKeyActionDown,modifiers,type,
        kUCKeyTranslateNoDeadKeysMask,&state,16,&length,chars);
    if (status || !length) return @"";
    return [NSString stringWithCharacters:chars length:length];
}


int kui_mac_layout_select(const char *identifier) {
    @autoreleasepool {
        if (!sources) discover();
        atomic_store(&dirty,false);
        NSString *wanted = identifier ? @(identifier) : @"";
        for (NSUInteger i=0; i<sources.count; i++) {
            if ([wanted isEqual:property(sources[i],kTISPropertyInputSourceID)]) {
                selected = sources[i];
                return (int)i+1;
            }
        }
        selected = CFBridgingRelease(TISCopyCurrentKeyboardLayoutInputSource());
        return 0;
    }
}
int kui_mac_layout_names(void) {
    if (!sources) discover();
    return textResult(titles);
}
int kui_mac_layout_id(int index) {
    if (!sources) discover();
    return textResult(index>0 && (NSUInteger)index<=sources.count ? property(sources[index-1],kTISPropertyInputSourceID) : @"");
}
int kui_mac_layout_title(void) { return textResult(property(selected,kTISPropertyLocalizedName)); }
int kui_mac_layout_key(int code) {
    @autoreleasepool {
        if (!selected || code<0 || code>=128) return textResult(@"");
        CFDataRef bytes = TISGetInputSourceProperty((__bridge TISInputSourceRef)selected,kTISPropertyUnicodeKeyLayoutData);
        const UCKeyboardLayout *data = bytes ? (const UCKeyboardLayout *)CFDataGetBytePtr(bytes) : NULL;
        return textResult(legend(data,code,LMGetKbdType()));
    }
}
int kui_mac_layout_character(int code, bool shift, bool option, bool capsLock) {
    @autoreleasepool {
        if (!selected || code<0 || code>=128) return textResult(@"");
        CFDataRef bytes = TISGetInputSourceProperty((__bridge TISInputSourceRef)selected,kTISPropertyUnicodeKeyLayoutData);
        const UCKeyboardLayout *data = bytes ? (const UCKeyboardLayout *)CFDataGetBytePtr(bytes) : NULL;
        /* UCKeyTranslate takes the high byte of EventRecord.modifiers. */
        UInt32 modifiers = ((shift ? shiftKey : 0) | (option ? optionKey : 0) | (capsLock ? alphaLock : 0)) >> 8;
        return textResult(character(data,code,modifiers,LMGetKbdType()));
    }
}

// A local NSEvent monitor observes only opted-in keys in the active window.
// Keep no event history or text. Reset the peak at the next chord.
static id monitor;
static bool watched[128], held[128], peak[128];
static int heldCount, peakCount;

static void observeKey(UInt16 code, bool down) {
    if (code>=128 || !watched[code] || held[code]==down) return;
    held[code]=down;
    if (down) {
        if (!heldCount) peakCount=0;
        if (++heldCount>=peakCount) {
            peakCount=heldCount;
            memcpy(peak,held,sizeof peak);
        }
    } else heldCount--;
}
void kui_mac_watch_key(int code) {
    if (code>=0 && code<128) watched[code]=true;
}
void kui_mac_monitor(bool enabled) {
    memset(watched,0,sizeof watched);
    memset(held,0,sizeof held);
    memset(peak,0,sizeof peak);
    heldCount=peakCount=0;
    if (monitor) {
        [NSEvent removeMonitor:monitor];
        monitor = nil;
    }
    if (!enabled || getenv("KUI_HEADLESS")) return;
    monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskKeyUp
        handler:^NSEvent *(NSEvent *event) {
            if (event.window.isKeyWindow && !event.isARepeat &&
                (event.type == NSEventTypeKeyUp || !(event.modifierFlags & NSEventModifierFlagCommand)))
                observeKey(event.keyCode, event.type == NSEventTypeKeyDown);
            return event;
        }];
}

int kui_mac_peak_count(void) { return peakCount; }
bool kui_mac_peak_key(int code) { return code>=0 && code<128 && peak[code]; }
