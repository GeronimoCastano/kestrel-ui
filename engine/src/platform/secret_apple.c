/* Secure storage on macOS and iOS. Each value is a generic password in the Keychain, with the app as its
 * service and the name as its account. Both are encoded by kui_secret_encode, so a store that compares
 * names without case still keeps two names apart. Items are not synchronised to iCloud. */
#include "../internal.h"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <TargetConditionals.h>
#include <stdlib.h>
#include <string.h>

/* Programs link libkui.a directly, so the archive itself has to name the framework. */
__asm__(".linker_option \"-framework\", \"CoreFoundation\"");
__asm__(".linker_option \"-framework\", \"Security\"");

static bool set_text(CFMutableDictionaryRef dictionary, CFStringRef key, const char *text) {
    CFStringRef value = CFStringCreateWithCString(NULL, text, kCFStringEncodingUTF8);
    if (value == NULL) return false;
    CFDictionarySetValue(dictionary, key, value);
    CFRelease(value);
    return true;
}

/* The query that selects one item. The caller releases it. */
static CFMutableDictionaryRef item_query(const char *app, const char *name) {
    char *service = kui_secret_encode(app);
    char *account = service != NULL ? kui_secret_encode(name) : NULL;
    CFMutableDictionaryRef query = NULL;
    if (account != NULL) {
        query = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks,
                                          &kCFTypeDictionaryValueCallBacks);
        if (query != NULL) {
            CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
            if (!set_text(query, kSecAttrService, service) || !set_text(query, kSecAttrAccount, account)) {
                CFRelease(query);
                query = NULL;
            }
        }
    }
    free(service);
    free(account);
    return query;
}

bool kui_platform_secret_write(const char *app, const char *name, const unsigned char *value, size_t length) {
    CFMutableDictionaryRef query = item_query(app, name);
    CFMutableDictionaryRef change = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks,
                                                              &kCFTypeDictionaryValueCallBacks);
    /* The bytes are only read during the calls below, so the Keychain need not get its own copy. */
    CFDataRef data = CFDataCreateWithBytesNoCopy(NULL, value, (CFIndex)length, kCFAllocatorNull);
    bool ok = false;
    if (query != NULL && change != NULL && data != NULL) {
        CFDictionarySetValue(change, kSecValueData, data);
        OSStatus status = SecItemUpdate(query, change);
        if (status == errSecItemNotFound) {
            CFDictionarySetValue(query, kSecValueData, data);
#if TARGET_OS_IPHONE
            /* Background code may read the value once the device has been unlocked after a restart, and a
             * backup never restores it onto another device. */
            CFDictionarySetValue(query, kSecAttrAccessible, kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly);
#endif
            status = SecItemAdd(query, NULL);
            if (status == errSecDuplicateItem) {
                /* Another writer added the item between the update and the add: update it instead. */
                CFDictionaryRemoveValue(query, kSecValueData);
                CFDictionaryRemoveValue(query, kSecAttrAccessible);
                status = SecItemUpdate(query, change);
            }
        }
        ok = status == errSecSuccess;
    }
    if (data != NULL) CFRelease(data);
    if (change != NULL) CFRelease(change);
    if (query != NULL) CFRelease(query);
    return ok;
}

static int copy_data(CFDataRef data, unsigned char **value, size_t *length) {
    CFIndex size = CFDataGetLength(data);
    unsigned char *copy = malloc((size_t)size + 1);
    if (copy == NULL) return -1;
    if (size > 0) memcpy(copy, CFDataGetBytePtr(data), (size_t)size);
    copy[size] = 0;
    *value = copy;
    *length = (size_t)size;
    return 1;
}

/* Takes the query over. */
static int read_item(CFMutableDictionaryRef query, unsigned char **value, size_t *length) {
    if (query == NULL) return -1;
    CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitOne);
    CFTypeRef found = NULL;
    OSStatus status = SecItemCopyMatching(query, &found);
    CFRelease(query);
    if (status == errSecItemNotFound) return 0;
    if (status != errSecSuccess || found == NULL || CFGetTypeID(found) != CFDataGetTypeID()) {
        if (found != NULL) CFRelease(found);
        return -1;
    }
    int kept = copy_data((CFDataRef)found, value, length);
    CFRelease(found);
    return kept;
}

int kui_platform_secret_read(const char *app, const char *name, unsigned char **value, size_t *length) {
    return read_item(item_query(app, name), value, length);
}

int kui_platform_earlier_secret(const char *service, const char *account, unsigned char **value, size_t *length) {
    CFMutableDictionaryRef query = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (query == NULL) return -1;
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    if (!set_text(query, kSecAttrService, service) || !set_text(query, kSecAttrAccount, account)) {
        CFRelease(query);
        return -1;
    }
    return read_item(query, value, length);
}

/* Data and texts come as they are, a number as its digits, and a list or a dictionary as an XML property list. */
int kui_platform_earlier_preference(const char *key, unsigned char **value, size_t *length) {
    CFStringRef name = CFStringCreateWithCString(NULL, key, kCFStringEncodingUTF8);
    CFPropertyListRef found = name != NULL ? CFPreferencesCopyAppValue(name, kCFPreferencesCurrentApplication) : NULL;
    if (name != NULL) CFRelease(name);
    if (found == NULL) return 0;
    CFTypeID type = CFGetTypeID(found);
    CFDataRef data = NULL;
    if (type == CFDataGetTypeID()) data = CFRetain(found);
    else if (type == CFStringGetTypeID() || type == CFNumberGetTypeID() || type == CFBooleanGetTypeID()) {
        CFStringRef text = type == CFStringGetTypeID() ? CFRetain(found)
                           : type == CFNumberGetTypeID() ? CFStringCreateWithFormat(NULL, NULL, CFSTR("%@"), found)
                           : CFRetain(CFBooleanGetValue(found) ? CFSTR("true") : CFSTR("false"));
        if (text != NULL) {
            data = CFStringCreateExternalRepresentation(NULL, text, kCFStringEncodingUTF8, '?');
            CFRelease(text);
        }
    } else data = CFPropertyListCreateData(NULL, found, kCFPropertyListXMLFormat_v1_0, 0, NULL);
    int kept = data != NULL ? copy_data(data, value, length) : -1;
    if (data != NULL) CFRelease(data);
    CFRelease(found);
    return kept;
}

bool kui_platform_secret_remove(const char *app, const char *name) {
    CFMutableDictionaryRef query = item_query(app, name);
    if (query == NULL) return false;
    OSStatus status = SecItemDelete(query);
    CFRelease(query);
    return status == errSecSuccess || status == errSecItemNotFound;
}
