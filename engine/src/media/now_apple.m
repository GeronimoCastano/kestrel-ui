/* The lock screen and Control Center of iOS, and the media keys and Now Playing of macOS. MediaPlayer is opened
 * at run time, so an app that shows nothing there does not load it. */
#import <MediaPlayer/MediaPlayer.h>
#include "now.h"

#include <dlfcn.h>
#if defined(SDL_PLATFORM_IOS)
#import <AVFoundation/AVFoundation.h>
#import <UIKit/UIKit.h>
typedef UIImage CoverImage;
/* A device looks at its loudspeaker to see whether the app plays. A simulator has none and has to be told, as on
 * macOS. */
#define KUI_TELL_STATE TARGET_OS_SIMULATOR
#else
#import <AppKit/AppKit.h>
typedef NSImage CoverImage;
#define KUI_TELL_STATE 1
#endif

static void *g_library;
static bool g_listening;

static Class class_of(NSString *name) { return NSClassFromString(name); }

/* The framework's own key, such as MPMediaItemPropertyTitle. */
static NSString *key(const char *name) {
    NSString *const __unsafe_unretained *at = (NSString *const __unsafe_unretained *)dlsym(g_library, name);
    return at != NULL ? *at : @"";
}

static NSString *text(const char *bytes) { return [NSString stringWithUTF8String:bytes] ?: @""; }

static MPRemoteCommandCenter *center(void) { return [class_of(@"MPRemoteCommandCenter") sharedCommandCenter]; }

static void on(MPRemoteCommand *command, int what) {
    [command addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *event) {
        double seconds = 0.0;
        if (what == KUI_NOW_SEEK) seconds = ((MPChangePlaybackPositionCommandEvent *)event).positionTime;
        if (what == KUI_NOW_LEAP) seconds = event.command == center().skipBackwardCommand ? -1.0 : 1.0;
        kui_now_command(what, seconds);
        return MPRemoteCommandHandlerStatusSuccess;
    }];
}

static bool open_library(void) {
    if (g_library == NULL)
        g_library = dlopen("/System/Library/Frameworks/MediaPlayer.framework/MediaPlayer", RTLD_LAZY);
    if (g_library == NULL || g_listening) return g_library != NULL;
    g_listening = true;
    MPRemoteCommandCenter *all = center();
    on(all.playCommand, KUI_NOW_PLAY);
    on(all.pauseCommand, KUI_NOW_PAUSE);
    on(all.stopCommand, KUI_NOW_PAUSE);
    on(all.togglePlayPauseCommand, KUI_NOW_TOGGLE);
    on(all.nextTrackCommand, KUI_NOW_NEXT);
    on(all.previousTrackCommand, KUI_NOW_PREVIOUS);
    on(all.changePlaybackPositionCommand, KUI_NOW_SEEK);
    on(all.skipForwardCommand, KUI_NOW_LEAP);
    on(all.skipBackwardCommand, KUI_NOW_LEAP);
#if defined(SDL_PLATFORM_IOS)
    /* A call pauses the sound, and the system says after it whether the person expects it back. */
    [NSNotificationCenter.defaultCenter addObserverForName:AVAudioSessionInterruptionNotification object:nil queue:nil
                                                usingBlock:^(NSNotification *note) {
        NSUInteger kind = [note.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
        NSUInteger options = [note.userInfo[AVAudioSessionInterruptionOptionKey] unsignedIntegerValue];
        if (kind == AVAudioSessionInterruptionTypeBegan) kui_now_command(KUI_NOW_BREAK, 0.0);
        else if (kind == AVAudioSessionInterruptionTypeEnded && (options & AVAudioSessionInterruptionOptionShouldResume) != 0)
            kui_now_command(KUI_NOW_RESUME, 0.0);
    }];
#endif
    return true;
}

static void enable(bool some, bool skips, bool seeks, bool leaps) {
    MPRemoteCommandCenter *all = center();
    all.playCommand.enabled = all.pauseCommand.enabled = all.stopCommand.enabled = all.togglePlayPauseCommand.enabled = some;
    all.nextTrackCommand.enabled = all.previousTrackCommand.enabled = some && skips;
    all.changePlaybackPositionCommand.enabled = some && seeks;
    all.skipForwardCommand.enabled = all.skipBackwardCommand.enabled = some && seeks && leaps;
}

void kui_now_system_show(KuiAppRec *app, const KuiNowShown *now, bool words) {
    (void)app;
    @autoreleasepool {
        if (!open_library()) return;
        static MPMediaItemArtwork *cover;
        static NSString *file;
        NSString *wanted = text(now->cover);
        if (words && ![wanted isEqualToString:file ?: @""]) {
            file = wanted;
            CoverImage *picture = wanted.length > 0 ? [[CoverImage alloc] initWithContentsOfFile:wanted] : nil;
            CGSize size = picture.size;
            cover = picture == nil ? nil : [[class_of(@"MPMediaItemArtwork") alloc] initWithBoundsSize:size
                                                                                   requestHandler:^CoverImage *(CGSize asked) {
                (void)asked;
                return picture;
            }];
        }
        NSMutableDictionary *info = [NSMutableDictionary dictionary];
        info[key("MPMediaItemPropertyTitle")] = text(now->title);
        if (now->artist[0] != '\0') info[key("MPMediaItemPropertyArtist")] = text(now->artist);
        if (now->album[0] != '\0') info[key("MPMediaItemPropertyAlbumTitle")] = text(now->album);
        if (cover != nil) info[key("MPMediaItemPropertyArtwork")] = cover;
        if (now->duration > 0.0) info[key("MPMediaItemPropertyPlaybackDuration")] = @(now->duration);
        else info[key("MPNowPlayingInfoPropertyIsLiveStream")] = @YES;
        info[key("MPNowPlayingInfoPropertyElapsedPlaybackTime")] = @(now->position);
        info[key("MPNowPlayingInfoPropertyPlaybackRate")] = @(now->rate);
        if (words) center().skipForwardCommand.preferredIntervals = center().skipBackwardCommand.preferredIntervals = @[@(now->leap)];
        enable(true, now->skips, now->duration > 0.0, now->timed || !now->skips);
        MPNowPlayingInfoCenter *shown = (id)[class_of(@"MPNowPlayingInfoCenter") defaultCenter];
        shown.nowPlayingInfo = info;
#if KUI_TELL_STATE
        shown.playbackState = now->playing ? MPNowPlayingPlaybackStatePlaying : MPNowPlayingPlaybackStatePaused;
#endif
    }
}

void kui_now_system_hide(void) {
    @autoreleasepool {
        MPNowPlayingInfoCenter *shown = (id)[class_of(@"MPNowPlayingInfoCenter") defaultCenter];
        shown.nowPlayingInfo = nil;
#if KUI_TELL_STATE
        shown.playbackState = MPNowPlayingPlaybackStateStopped;
#endif
        enable(false, false, false, false);
    }
}

bool kui_now_system_stays(void) {
#if defined(SDL_PLATFORM_IOS)
    id modes = [NSBundle.mainBundle objectForInfoDictionaryKey:@"UIBackgroundModes"];
    return [modes isKindOfClass:NSArray.class] && [modes containsObject:@"audio"];
#else
    return false;
#endif
}
