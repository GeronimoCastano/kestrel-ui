/* Replacing an installed app with a newer version of itself.
 *
 * kui/updates.kes decides when to look for a release and what to say about it. This file does the
 * parts that touch the system: how this copy was installed, whether a release is signed by the
 * app's developer, and swapping the files.
 *
 * A release is unpacked next to the installed copy while the app runs, so the swap itself is two
 * renames in one folder. The swap happens after the window closes: a running app may still load
 * files from its package. Windows locks a running program, so there the release's installer waits
 * for the app to exit. */
#include "internal.h"
#include "monocypher/monocypher-ed25519.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__APPLE__) && TARGET_OS_OSX
#define KUI_UPDATE_MAC 1
#include <CoreFoundation/CoreFoundation.h>
#include <sys/sysctl.h>
#include <unistd.h>
#elif defined(__linux__) && !defined(__ANDROID__)
#define KUI_UPDATE_LINUX 1
#include <sys/stat.h>
#include <unistd.h>
#endif
#if defined(KUI_UPDATE_MAC) || defined(KUI_UPDATE_LINUX)
#define KUI_UPDATE_SWAP 1 /* the app replaces its own files */
#endif

int kui_package_dir_byte(int index) {
    const char *base = SDL_GetBasePath();
    return base != NULL && index >= 0 && (size_t)index < strlen(base) ? (unsigned char)base[index] : -1;
}

static bool hex_bytes(const char *text, unsigned char *out, size_t length) {
    if (text == NULL || strlen(text) != length * 2) return false;
    for (size_t i = 0; i < length * 2; i++) {
        char c = text[i];
        int value = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                  : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (value < 0) return false;
        out[i / 2] = (unsigned char)(i % 2 == 0 ? value << 4 : out[i / 2] | value);
    }
    return true;
}

bool kui_update_verify(const char *text, const char *signature, const char *key) {
    unsigned char s[64], k[32];
    return text != NULL && hex_bytes(signature, s, sizeof(s)) && hex_bytes(key, k, sizeof(k)) &&
           crypto_ed25519_check(s, k, (const unsigned char *)text, strlen(text)) == 0;
}

static bool file_matches(const char *path, const char *sha512) {
    unsigned char wanted[64], found[64], buffer[65536];
    if (!hex_bytes(sha512, wanted, sizeof(wanted))) return false;
    SDL_IOStream *file = SDL_IOFromFile(path, "rb");
    if (file == NULL) return false;
    crypto_sha512_ctx hash;
    crypto_sha512_init(&hash);
    size_t got;
    while ((got = SDL_ReadIO(file, buffer, sizeof(buffer))) > 0) crypto_sha512_update(&hash, buffer, got);
    bool whole = SDL_GetIOStatus(file) == SDL_IO_STATUS_EOF;
    SDL_CloseIO(file);
    crypto_sha512_final(&hash, found);
    return whole && memcmp(wanted, found, sizeof(found)) == 0;
}

/* One release at a time. The thread writes paths before it publishes state. */
static struct {
    KuiApp app;
    int msg;
    char *file, *sha512;
    char *target;  /* what the release replaces */
    char *staging; /* the folder or file next to it that holds the release */
    char *staged;  /* the replacement inside staging */
    SDL_AtomicInt state;
} g_update;

#if defined(KUI_UPDATE_SWAP) || defined(_WIN32)
static char *joined(const char *a, const char *b, const char *c) {
    char *out = NULL;
    return SDL_asprintf(&out, "%s%s%s", a, b, c) < 0 ? NULL : out;
}

static bool exists(const char *path) { return path != NULL && SDL_GetPathInfo(path, NULL); }

static bool start_detached(const char *const *args) {
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process *process = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (process == NULL) return false;
    SDL_DestroyProcess(process); /* frees the handle; the program keeps running */
    return true;
}
#endif

#if defined(KUI_UPDATE_SWAP)
/* Runs a system tool and waits for it. Arguments never pass through a shell. */
static bool tool(const char *const *args) {
    SDL_Process *process = SDL_CreateProcess(args, false);
    if (process == NULL) return false;
    int code = -1;
    bool done = SDL_WaitProcess(process, true, &code);
    SDL_DestroyProcess(process);
    return done && code == 0;
}

static void discard(const char *path) {
    if (exists(path)) tool((const char *[]){"/bin/rm", "-rf", "--", path, NULL});
}

static char *folder_of(const char *path) {
    const char *slash = strrchr(path, '/');
    char *out = SDL_strdup(path);
    if (out != NULL) out[slash != NULL && slash != path ? slash - path : 1] = '\0';
    return out;
}

/* A hidden sibling, so that renaming it over the original stays within one volume. */
static char *sibling(const char *path, const char *suffix) {
    char *folder = folder_of(path);
    const char *slash = strrchr(path, '/');
    char *out = NULL;
    if (folder != NULL && slash != NULL &&
        SDL_asprintf(&out, "%s/.%s%s", folder, slash + 1, suffix) < 0) out = NULL;
    SDL_free(folder);
    return out;
}

static bool replaceable(const char *path) {
    char *folder = folder_of(path);
    bool can = folder != NULL && access(folder, W_OK) == 0 && access(path, W_OK) == 0;
    SDL_free(folder);
    return can;
}
#endif

/* The folder that holds the app's files, without its last slash. */
#if defined(_WIN32) || defined(KUI_UPDATE_LINUX)
static char *base_folder(void) {
    const char *base = SDL_GetBasePath();
    char *out = base != NULL ? SDL_strdup(base) : NULL;
    size_t length = out != NULL ? strlen(out) : 0;
    if (length > 1 && (out[length - 1] == '/' || out[length - 1] == '\\')) out[length - 1] = '\0';
    return out;
}
#endif

/* How this copy was installed, and in target what a release would replace. */
static int detect(char **target) {
    *target = NULL;
#if defined(KUI_UPDATE_MAC)
    static const char inside[] = "/Contents/Resources/";
    const char *base = SDL_GetBasePath();
    size_t length = base != NULL ? strlen(base) : 0, tail = sizeof(inside) - 1;
    if (length <= tail + 4 || strcmp(base + length - tail, inside) != 0 ||
        strncmp(base + length - tail - 4, ".app", 4) != 0) return KUI_UPDATE_NONE;
    char *bundle = SDL_strdup(base);
    if (bundle == NULL) return KUI_UPDATE_NONE;
    bundle[length - tail] = '\0';
    char *receipt = joined(bundle, "/Contents/_MASReceipt/receipt", "");
    bool store = exists(receipt);
    SDL_free(receipt);
    if (store) {
        SDL_free(bundle);
        return KUI_UPDATE_NONE;
    }
    *target = bundle;
    /* macOS runs a downloaded app from a read-only copy until someone moves it out of Downloads. */
    if (strstr(bundle, "/AppTranslocation/") != NULL || !replaceable(bundle)) return KUI_UPDATE_MANUAL;
    return KUI_UPDATE_MAC_APP;
#elif defined(_WIN32)
    char *folder = base_folder();
    char *uninstaller = folder != NULL ? joined(folder, "\\uninstall.exe", "") : NULL;
    bool installed = exists(uninstaller);
    SDL_free(uninstaller);
    *target = folder;
    return installed ? KUI_UPDATE_WINDOWS_SETUP : KUI_UPDATE_MANUAL;
#elif defined(KUI_UPDATE_LINUX)
    if (getenv("SNAP") != NULL || exists("/.flatpak-info")) return KUI_UPDATE_NONE;
    const char *image = getenv("APPIMAGE"), *mount = getenv("APPDIR"), *base = SDL_GetBasePath();
    /* A program that an AppImage started inherits its variables, so check that they are ours. */
    if (image != NULL && mount != NULL && mount[0] != '\0' && base != NULL &&
        strncmp(base, mount, strlen(mount)) == 0 && exists(image)) {
        *target = SDL_strdup(image);
        return *target != NULL && replaceable(*target) ? KUI_UPDATE_APPIMAGE : KUI_UPDATE_MANUAL;
    }
    char *folder = base_folder();
    char *start = folder != NULL ? joined(folder, "/AppRun", "") : NULL;
    bool portable = exists(start);
    SDL_free(start);
    *target = folder;
    return portable && replaceable(folder) ? KUI_UPDATE_FOLDER : KUI_UPDATE_MANUAL;
#else
    return KUI_UPDATE_NONE;
#endif
}

int kui_update_kind(void) {
    char *target;
    int kind = detect(&target);
    SDL_free(target);
    return kind;
}

#if defined(KUI_UPDATE_MAC)
/* False when the bundle asks for a newer macOS than this one. */
static bool system_is_new_enough(const char *bundle) {
    bool enough = true;
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)bundle, (CFIndex)strlen(bundle), true);
    CFDictionaryRef info = url != NULL ? CFBundleCopyInfoDictionaryInDirectory(url) : NULL;
    CFTypeRef minimum = info != NULL ? CFDictionaryGetValue(info, CFSTR("LSMinimumSystemVersion")) : NULL;
    char wanted[32] = "", current[32] = "";
    size_t size = sizeof(current);
    if (minimum != NULL && CFGetTypeID(minimum) == CFStringGetTypeID() &&
        CFStringGetCString(minimum, wanted, sizeof(wanted), kCFStringEncodingUTF8) &&
        sysctlbyname("kern.osproductversion", current, &size, NULL, 0) == 0) {
        int a[3] = {0}, b[3] = {0};
        sscanf(wanted, "%d.%d.%d", &a[0], &a[1], &a[2]);
        sscanf(current, "%d.%d.%d", &b[0], &b[1], &b[2]);
        for (int i = 0; i < 3; i++) {
            if (a[i] != b[i]) {
                enough = a[i] < b[i];
                break;
            }
        }
    }
    if (info != NULL) CFRelease(info);
    if (url != NULL) CFRelease(url);
    return enough;
}
#endif

#if defined(KUI_UPDATE_SWAP)
/* The one entry of an unpacked release, as a path. */
static char *only_entry(const char *folder, const char *pattern) {
    int count = 0;
    char **found = SDL_GlobDirectory(folder, pattern, 0, &count);
    char *out = NULL;
    for (int i = 0; found != NULL && i < count; i++) {
        if (strchr(found[i], '/') != NULL) continue;
        if (out != NULL) { /* more than one */
            SDL_free(out);
            out = NULL;
            break;
        }
        out = joined(folder, "/", found[i]);
    }
    SDL_free(found);
    return out;
}
#endif

static int unpack(int kind) {
#if defined(KUI_UPDATE_SWAP)
    g_update.staging = sibling(g_update.target, ".update");
    if (g_update.staging == NULL) return KUI_UPDATE_FAILED;
    discard(g_update.staging);
#endif
#if defined(KUI_UPDATE_MAC)
    (void)kind;
    if (!SDL_CreateDirectory(g_update.staging) ||
        !tool((const char *[]){"/usr/bin/ditto", "-x", "-k", g_update.file, g_update.staging, NULL}))
        return KUI_UPDATE_FAILED;
    g_update.staged = only_entry(g_update.staging, "*.app");
    if (g_update.staged == NULL ||
        !tool((const char *[]){"/usr/bin/codesign", "--verify", "--deep", "--strict", g_update.staged, NULL}))
        return KUI_UPDATE_FAILED;
    return system_is_new_enough(g_update.staged) ? KUI_UPDATE_READY : KUI_UPDATE_OLD_SYSTEM;
#elif defined(_WIN32)
    (void)kind;
    return KUI_UPDATE_READY;
#elif defined(KUI_UPDATE_LINUX)
    if (kind == KUI_UPDATE_APPIMAGE) {
        g_update.staged = SDL_strdup(g_update.staging);
        return g_update.staged != NULL && SDL_CopyFile(g_update.file, g_update.staged) &&
               chmod(g_update.staged, 0755) == 0 ? KUI_UPDATE_READY : KUI_UPDATE_FAILED;
    }
    if (!SDL_CreateDirectory(g_update.staging) ||
        !tool((const char *[]){"tar", "-xzf", g_update.file, "-C", g_update.staging, NULL}))
        return KUI_UPDATE_FAILED;
    g_update.staged = only_entry(g_update.staging, "*");
    char *start = g_update.staged != NULL ? joined(g_update.staged, "/AppRun", "") : NULL;
    bool whole = exists(start);
    SDL_free(start);
    return whole ? KUI_UPDATE_READY : KUI_UPDATE_FAILED;
#else
    (void)kind;
    return KUI_UPDATE_FAILED;
#endif
}

static void update_forget(void) {
    SDL_free(g_update.file);
    SDL_free(g_update.sha512);
    SDL_free(g_update.target);
    SDL_free(g_update.staging);
    SDL_free(g_update.staged);
    g_update.file = g_update.sha512 = g_update.target = g_update.staging = g_update.staged = NULL;
}

static int prepare_main(void *data) {
    (void)data;
    int kind = detect(&g_update.target);
    int state = KUI_UPDATE_DAMAGED;
    if (file_matches(g_update.file, g_update.sha512)) state = unpack(kind);
#if defined(KUI_UPDATE_SWAP)
    /* The unpacked copy replaces the download; a failed one is of no use to anyone. */
    if (state != KUI_UPDATE_READY) discard(g_update.staging);
    SDL_RemovePath(g_update.file);
#endif
    SDL_SetAtomicInt(&g_update.state, state);
    kui_app_post(g_update.app, g_update.msg, NULL);
    kui_wake(g_update.app);
    return 0;
}

bool kui_update_prepare(KuiApp app, const char *file, const char *sha512, int msg) {
    int state = SDL_GetAtomicInt(&g_update.state);
    int kind = kui_update_kind();
    if (file == NULL || sha512 == NULL || state == KUI_UPDATE_BUSY || kind == KUI_UPDATE_NONE ||
        kind == KUI_UPDATE_MANUAL) return false;
    update_forget();
    g_update.app = app;
    g_update.msg = msg;
    g_update.file = SDL_strdup(file);
    g_update.sha512 = SDL_strdup(sha512);
    SDL_SetAtomicInt(&g_update.state, KUI_UPDATE_BUSY);
    SDL_Thread *thread = SDL_CreateThread(prepare_main, "kui-update", NULL);
    if (thread == NULL) {
        SDL_SetAtomicInt(&g_update.state, KUI_UPDATE_FAILED);
        return false;
    }
    SDL_DetachThread(thread);
    return true;
}

int kui_update_state(void) { return SDL_GetAtomicInt(&g_update.state); }

bool kui_update_install(bool relaunch) {
    if (SDL_GetAtomicInt(&g_update.state) != KUI_UPDATE_READY) return false;
    SDL_SetAtomicInt(&g_update.state, 0);
#if defined(_WIN32)
    /* The download waited in the user's folder, perhaps for days: check it again before it runs. */
    if (!file_matches(g_update.file, g_update.sha512)) return false;
    return start_detached((const char *[]){g_update.file, "/S", "/UPDATE", relaunch ? "/RELAUNCH" : NULL, NULL});
#elif defined(KUI_UPDATE_SWAP)
    bool folder = kui_update_kind() == KUI_UPDATE_FOLDER; /* the swap deletes what this looks at */
    char *old = sibling(g_update.target, ".old");
    if (old == NULL) return false;
    discard(old);
    bool moved = rename(g_update.target, old) == 0;
    bool installed = moved && rename(g_update.staged, g_update.target) == 0;
    if (moved && !installed) rename(old, g_update.target); /* put the working copy back */
    if (installed) discard(old);
    discard(g_update.staging);
    SDL_free(old);
    if (!relaunch) return installed;
#if defined(KUI_UPDATE_MAC)
    (void)folder;
    return start_detached((const char *[]){"/usr/bin/open", "-n", g_update.target, NULL}) && installed;
#else
    char *start = folder ? joined(g_update.target, "/AppRun", "") : SDL_strdup(g_update.target);
    bool started = start != NULL && start_detached((const char *[]){start, NULL});
    SDL_free(start);
    return started && installed;
#endif
#else
    (void)relaunch;
    return false;
#endif
}
