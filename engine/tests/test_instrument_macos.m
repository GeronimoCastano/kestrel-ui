// Run the same instrument graph without sending audio to the speakers.
#import "../src/platform/instrument_macos.m"
#include <assert.h>

// Silence the live engine while its audio thread renders. Output volume stays at zero.
static void checkLiveSilence(void) {
    kui_midi_mix(0,16);
    NSDate *start = [NSDate date];
    int count = 0;
    while (-start.timeIntervalSinceNow < 6) @autoreleasepool {
        kui_midi_note(60+arc4random_uniform(12),80);
        if (arc4random_uniform(4)==0) { kui_midi_silence(); count++; }
        usleep(arc4random_uniform(4000));
    }
    assert(engine.running);
    printf("Survived %d live silences\n",count);
}

static float render(void) {
    AVAudioPCMBuffer *buffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:engine.manualRenderingFormat frameCapacity:512];
    float peak = 0;
    for (int i = 0; i < 20; ++i) {
        NSError *err = nil;
        AVAudioEngineManualRenderingStatus result = [engine renderOffline:512 toBuffer:buffer error:&err];
        assert(result == AVAudioEngineManualRenderingStatusSuccess);
        for (int j = 0; j < buffer.frameLength; ++j)
            peak = fmaxf(peak, fabsf(buffer.floatChannelData[0][j]));
    }
    return peak;
}

// Inspect the four fundamentals in the same quarter-second of sampler output.
static void checkChord(void) {
    const int notes[] = {60,65,69,72};
    double re[4] = {0}, im[4] = {0};
    AVAudioPCMBuffer *buffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:engine.manualRenderingFormat frameCapacity:512];
    for (int i=0;i<4;i++) kui_midi_note(notes[i],80);
    for (int block=0;block<22;block++) {
        NSError *err = nil;
        assert([engine renderOffline:512 toBuffer:buffer error:&err] == AVAudioEngineManualRenderingStatusSuccess);
        for (int i=0;i<4;i++) {
            double frequency = 440 * exp2((notes[i]-69)/12.0);
            for (int j=0;j<buffer.frameLength;j++) {
                double angle = 2*M_PI*frequency*(512*block+j)/44100;
                re[i] += buffer.floatChannelData[0][j]*cos(angle);
                im[i] += buffer.floatChannelData[0][j]*sin(angle);
            }
        }
    }
    for (int i=0;i<4;i++) {
        double magnitude = 2*hypot(re[i],im[i])/(22*512);
        printf("Pitch %d amplitude %.6f\n",notes[i],magnitude);
        assert(magnitude > 0.0001);
    }
    kui_midi_silence();
}

int main(void) {
    @autoreleasepool {
        assert(kui_midi_open(0));
        checkLiveSilence();
        [engine stop];
        NSError *err = nil;
        AVAudioFormat *format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:44100 channels:2];
        assert([engine enableManualRenderingMode:AVAudioEngineManualRenderingModeOffline format:format maximumFrameCount:512 error:&err]);
        for (int program = 0; program < 7; program += (program==0 ? 1 : program==1 ? 3 : 2)) {
            assert(kui_midi_open(program));
            kui_midi_mix(72,16);
            if (program == 0) checkChord();
            kui_midi_note(48,62);
            kui_midi_note(64,80);
            kui_midi_note(67,80);
            float peak = render();
            printf("Program %d, peak %.4f\n",program,peak);
            assert(peak > 0.001f);
            kui_midi_silence();
            render();
            float quiet = render();
            printf("After silence %.6f\n",quiet);
            assert(quiet < 0.001f);
        }
    }
}
