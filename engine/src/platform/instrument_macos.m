#include <Availability.h>
@import AVFoundation;
#include "kui/kui.h"

// AVAudioEngine owns the real-time render thread. The UI sends only MIDI events.
static AVAudioEngine *engine;
static AVAudioUnitSampler *sampler;
static AVAudioUnitReverb *hall;

bool kui_midi_open(int program) {
    @autoreleasepool {
        if (program < 0 || program > 127) return false;
        NSError *error = nil;
        if (!engine) {
            engine = [AVAudioEngine new];
            sampler = [AVAudioUnitSampler new];
            hall = [AVAudioUnitReverb new];
            [hall loadFactoryPreset:AVAudioUnitReverbPresetMediumHall];
            [engine attachNode:sampler];
            [engine attachNode:hall];
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 270000
            if (@available(macOS 27.0, *)) {
                if (![engine connect:sampler to:hall format:nil error:&error] ||
                    ![engine connect:hall to:engine.mainMixerNode format:nil error:&error]) {
                    kui_midi_close();
                    return false;
                }
            } else
#endif
            {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                [engine connect:sampler to:hall format:nil];
                [engine connect:hall to:engine.mainMixerNode format:nil];
#pragma clang diagnostic pop
            }
        }
        NSURL *bank = [NSURL fileURLWithPath:@"/System/Library/Components/CoreAudio.component/Contents/Resources/gs_instruments.dls"];
        if (![sampler loadSoundBankInstrumentAtURL:bank program:(uint8_t)program bankMSB:0x79 bankLSB:0 error:&error] ||
            (!engine.running && ![engine startAndReturnError:&error])) {
            NSLog(@"MIDI instrument unavailable: %@", error);
            return false;
        }
        return true;
    }
}

void kui_midi_note(int pitch, int velocity) {
    if (pitch < 0 || pitch > 127 || velocity < 0 || velocity > 127) return;
    if (velocity > 0) [sampler startNote:pitch withVelocity:velocity onChannel:0];
    else [sampler stopNote:pitch onChannel:0];
}

void kui_midi_silence(void) {
    [sampler sendController:120 withValue:0 onChannel:0];
    [sampler sendController:123 withValue:0 onChannel:0];
    // Do not reset the sampler here. Resetting it during a render aborts CoreAudio.
    [hall reset];
}

void kui_midi_mix(int volume, int reverb) {
    engine.mainMixerNode.outputVolume = volume / 100.0f;
    hall.wetDryMix = reverb;
}

void kui_midi_close(void) {
    [engine stop];
    engine = nil;
    sampler = nil;
    hall = nil;
}
