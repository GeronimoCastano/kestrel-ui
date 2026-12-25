/* Video and sound on macOS and iOS, through AVPlayer. */
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#include "../internal.h"
#include "player.h"
__asm__(".linker_option \"-framework\", \"AVFoundation\"");
__asm__(".linker_option \"-framework\", \"CoreMedia\"");
__asm__(".linker_option \"-framework\", \"CoreVideo\"");

@interface KuiApplePlayer : NSObject {
@public
    AVPlayer *player;
    AVPlayerItem *item;
    AVPlayerItemVideoOutput *output;
    CGSize size;     /* as it shows, after a phone's rotation */
    CGSize asked;    /* the size of the output's pictures, or zero for the video's own */
    float frames;    /* a second */
    float rate;
    bool playing, seeking, ended;
    int seeks;
    CVPixelBufferRef held;
}
@end

@implementation KuiApplePlayer
- (void)observeValueForKeyPath:(NSString *)path ofObject:(id)object change:(NSDictionary *)change context:(void *)context {
    (void)path; (void)object; (void)change; (void)context;
    kui_player_woke();
}
- (void)finished:(NSNotification *)note {
    (void)note;
    dispatch_async(dispatch_get_main_queue(), ^{ self->ended = true; kui_player_woke(); });
}
@end

static NSArray<NSString *> *watched(void) { return @[@"status", @"presentationSize", @"playbackLikelyToKeepUp"]; }

/* Pictures of the size on the screen: the system scales while it decodes, which costs less than a copy of
 * every pixel of a 4K film. */
static void add_output(KuiApplePlayer *p) {
    NSMutableDictionary *want = [@{(id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)} mutableCopy];
    if (p->asked.width > 0) {
        want[(id)kCVPixelBufferWidthKey] = @(p->asked.width);
        want[(id)kCVPixelBufferHeightKey] = @(p->asked.height);
    }
    if (p->output != nil) [p->item removeOutput:p->output];
    p->output = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:want];
    [p->item addOutput:p->output];
}

void *kui_player_system_open(const char *address, bool file, char *problem, size_t size) {
    NSString *text = [NSString stringWithUTF8String:address];
    NSURL *url = text == nil ? nil : file ? [NSURL fileURLWithPath:text] : [NSURL URLWithString:text];
    if (url == nil) {
        SDL_strlcpy(problem, "The address is not valid", size);
        return NULL;
    }
#if defined(SDL_PLATFORM_IOS)
    /* A film keeps its sound when the phone's switch is on silent, as in every other player. */
    [AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryPlayback error:nil];
#endif
    KuiApplePlayer *p = [KuiApplePlayer new];
    p->rate = 1.0f;
    p->item = [AVPlayerItem playerItemWithURL:url];
    p->item.audioTimePitchAlgorithm = AVAudioTimePitchAlgorithmTimeDomain;
    add_output(p);
    p->player = [AVPlayer playerWithPlayerItem:p->item];
    p->player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
    for (NSString *key in watched()) [p->item addObserver:p forKeyPath:key options:0 context:NULL];
    [p->player addObserver:p forKeyPath:@"timeControlStatus" options:0 context:NULL];
    [NSNotificationCenter.defaultCenter addObserver:p selector:@selector(finished:)
                                               name:AVPlayerItemDidPlayToEndTimeNotification object:p->item];
    return (void *)CFBridgingRetain(p);
}

void kui_player_system_close(void *player) {
    KuiApplePlayer *p = CFBridgingRelease(player);
    kui_player_system_done((__bridge void *)p);
    [NSNotificationCenter.defaultCenter removeObserver:p];
    for (NSString *key in watched()) [p->item removeObserver:p forKeyPath:key];
    [p->player removeObserver:p forKeyPath:@"timeControlStatus"];
    [p->player pause];
    [p->player replaceCurrentItemWithPlayerItem:nil];
}

void kui_player_system_play(void *player, bool playing) {
    KuiApplePlayer *p = (__bridge KuiApplePlayer *)player;
    p->playing = playing;
    if (playing) p->player.rate = p->rate;
    else [p->player pause];
}

void kui_player_system_seek(void *player, double seconds) {
    KuiApplePlayer *p = (__bridge KuiApplePlayer *)player;
    int turn = ++p->seeks;
    p->seeking = true;
    p->ended = false;
    [p->item seekToTime:CMTimeMakeWithSeconds(seconds, 90000) toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero
      completionHandler:^(BOOL finished) {
        (void)finished;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (turn == p->seeks) p->seeking = false;
            kui_player_woke();
        });
    }];
}

void kui_player_system_volume(void *player, double volume) { ((__bridge KuiApplePlayer *)player)->player.volume = (float)volume; }

void kui_player_system_rate(void *player, double rate) {
    KuiApplePlayer *p = (__bridge KuiApplePlayer *)player;
    p->rate = (float)rate;
    if (p->playing && !p->ended) p->player.rate = p->rate;
}

static double seconds_of(CMTime time) { return CMTIME_IS_NUMERIC(time) ? CMTimeGetSeconds(time) : 0.0; }

void kui_player_system_now(void *player, KuiPlayerNow *now) {
    KuiApplePlayer *p = (__bridge KuiApplePlayer *)player;
    if (p->item.status == AVPlayerItemStatusFailed) {
        now->state = KUI_PLAYER_FAILED;
        NSString *why = p->item.error.localizedDescription ?: @"The system cannot play this";
        SDL_strlcpy(now->problem, why.UTF8String, sizeof(now->problem));
        return;
    }
    now->seeking = p->seeking;
    if (p->item.status != AVPlayerItemStatusReadyToPlay) { now->state = KUI_PLAYER_LOADING; return; }
    now->position = seconds_of(p->item.currentTime);
    now->duration = seconds_of(p->item.duration);
    CMTimeRange loaded = p->item.loadedTimeRanges.lastObject.CMTimeRangeValue;
    now->buffered = p->item.loadedTimeRanges.count > 0 ? seconds_of(CMTimeRangeGetEnd(loaded)) : 0.0;
    p->size = p->item.presentationSize;
    now->width = (int)lround(p->size.width);
    now->height = (int)lround(p->size.height);
    if (p->frames <= 0.0f)
        for (AVPlayerItemTrack *track in p->item.tracks) if (track.assetTrack.nominalFrameRate > 0.0f) p->frames = track.assetTrack.nominalFrameRate;
    now->frame_ms = p->frames > 0.0f ? 1000.0 / p->frames : 0.0;
    if (p->ended) now->state = KUI_PLAYER_ENDED;
    else if (!p->playing) now->state = KUI_PLAYER_PAUSED;
    else if (p->player.timeControlStatus == AVPlayerTimeControlStatusWaitingToPlayAtSpecifiedRate) now->state = KUI_PLAYER_WAITING;
    else if (p->player.timeControlStatus == AVPlayerTimeControlStatusPaused) {
        /* The player stops a moment before it reports the end. A call or another app can pause it too. */
        bool end = now->duration > 0.0 && now->position >= now->duration - 0.1;
        if (!end && !p->seeking) { p->playing = false; now->state = KUI_PLAYER_PAUSED; }
    }
    else now->state = KUI_PLAYER_PLAYING;
}

bool kui_player_system_ready(void *player) {
    KuiApplePlayer *p = (__bridge KuiApplePlayer *)player;
    return p->item.status == AVPlayerItemStatusReadyToPlay && [p->output hasNewPixelBufferForItemTime:p->item.currentTime];
}

bool kui_player_system_picture(void *player, int width, int height, KuiPlayerPicture *out) {
    KuiApplePlayer *p = (__bridge KuiApplePlayer *)player;
    kui_player_system_done(player);
    p->held = [p->output copyPixelBufferForItemTime:p->item.currentTime itemTimeForDisplay:NULL];
    if (p->held == NULL) return false;
    if (CVPixelBufferLockBaseAddress(p->held, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) {
        CVPixelBufferRelease(p->held);
        p->held = NULL;
        return false;
    }
    *out = (KuiPlayerPicture){(int)CVPixelBufferGetWidth(p->held), (int)CVPixelBufferGetHeight(p->held),
                              CVPixelBufferGetBytesPerRow(p->held), true, CVPixelBufferGetBaseAddress(p->held)};
    int want_w = 0, want_h = 0;
    kui_player_fit((int)p->size.width, (int)p->size.height, width, height, &want_w, &want_h);
    if (want_w != (int)p->asked.width || want_h != (int)p->asked.height) { p->asked = CGSizeMake(want_w, want_h); add_output(p); }
    return true;
}

void kui_player_system_done(void *player) {
    KuiApplePlayer *p = (__bridge KuiApplePlayer *)player;
    if (p->held == NULL) return;
    CVPixelBufferUnlockBaseAddress(p->held, kCVPixelBufferLock_ReadOnly);
    CVPixelBufferRelease(p->held);
    p->held = NULL;
}
