/* Reading text aloud on macOS and iOS. */
#import <AVFoundation/AVFoundation.h>
#include "../internal.h"
__asm__(".linker_option \"-framework\", \"AVFoundation\"");

static AVSpeechSynthesizer *g_speaker;

/* The best voice that the person has for the language, and among equal ones the system's own choice. */
static AVSpeechSynthesisVoice *voice_for(const char *language) {
    AVSpeechSynthesisVoice *best = [AVSpeechSynthesisVoice voiceWithLanguage:language[0] != '\0' ? @(language) : nil];
    if (language[0] == '\0') return best;
    int match = best != nil ? kui_speech_match(language, best.language.UTF8String) : 0;
    if (match == 0) best = nil;
    for (AVSpeechSynthesisVoice *voice in AVSpeechSynthesisVoice.speechVoices) {
        int fits = kui_speech_match(language, voice.language.UTF8String);
        if (fits == 0 || fits < match || (fits == match && voice.quality <= best.quality)) continue;
        best = voice;
        match = fits;
    }
    return best;
}

bool kui_system_say(KuiAppRec *app, const char *text, const char *language, double rate) {
    @autoreleasepool {
        NSString *words = @(text);
        AVSpeechSynthesisVoice *voice = voice_for(language);
        if (words == nil) return false;
        if (voice == nil && language[0] != '\0') {
            kui_system_error(app, "this device has no voice for the language");
            return false;
        }
        if (g_speaker == nil) g_speaker = [AVSpeechSynthesizer new];
        [g_speaker stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
        AVSpeechUtterance *spoken = [AVSpeechUtterance speechUtteranceWithString:words];
        spoken.voice = voice;
        spoken.rate = (float)SDL_clamp(AVSpeechUtteranceDefaultSpeechRate * rate, AVSpeechUtteranceMinimumSpeechRate, AVSpeechUtteranceMaximumSpeechRate);
        [g_speaker speakUtterance:spoken];
    }
    return true;
}

void kui_system_hush(KuiAppRec *app) {
    (void)app;
    [g_speaker stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
}

bool kui_system_voice(KuiAppRec *app, const char *language) {
    (void)app;
    @autoreleasepool { return voice_for(language) != nil; }
}
