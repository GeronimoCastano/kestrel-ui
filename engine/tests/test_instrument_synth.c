/* Renders the built-in synthesizer without an audio device. */
#include "../src/platform/instrument_synth.c"

#include <stdio.h>

static int failures;
#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #condition); \
            failures++; \
        } \
    } while (0)

static float peak(const float *samples, int count) {
    float high = 0;
    for (int i = 0; i < count; i++) high = SDL_max(high, fabsf(samples[i]));
    return high;
}

/* Amplitude of one frequency, by correlation. */
static float tone(const float *samples, int count, float hertz) {
    double re = 0, im = 0;
    for (int i = 0; i < count; i++) {
        double angle = SYNTH_TAU * (double)hertz * i / SYNTH_RATE;
        re += samples[i] * cos(angle);
        im += samples[i] * sin(angle);
    }
    return (float)(2 * sqrt(re * re + im * im) / count);
}

int main(void) {
    static float out[SYNTH_RATE];
    const int programs[] = {11, 12, 108, 114, 0};
    for (int i = 0; i < 5; i++) {
        g_timbre = timbre_for(programs[i]);
        memset(g_voices, 0, sizeof(g_voices));
        synth_note(69, 90);
        synth_render(out, SYNTH_RATE / 4);
        CHECK(peak(out, SYNTH_RATE / 4) > 0.1f && peak(out, SYNTH_RATE / 4) < 1.0f);
        CHECK(fabsf(out[0]) < 0.001f);
        CHECK(tone(out, SYNTH_RATE / 4, 440) > 4 * tone(out, SYNTH_RATE / 4, 466.16f));
    }
    /* The woodblock is a knock: gone within a fifth of a second. */
    g_timbre = timbre_for(115);
    memset(g_voices, 0, sizeof(g_voices));
    synth_note(76, 90);
    synth_render(out, SYNTH_RATE);
    CHECK(peak(out, SYNTH_RATE / 50) > 0.1f);
    CHECK(peak(out + SYNTH_RATE / 5, SYNTH_RATE / 5) < 0.001f);
    CHECK(!g_voices[0].active);

    /* Fast typing reuses voices, a chord does not clip, and silence fades instead of cutting. */
    g_timbre = timbre_for(11);
    for (int i = 0; i < 40; i++) synth_note(60 + i % 12, 127);
    synth_render(out, 4800);
    CHECK(peak(out, 4800) > 0.2f && peak(out, 4800) <= 1.0f);
    synth_silence();
    synth_render(out, 4800);
    CHECK(peak(out + 2400, 2400) < 0.001f);
    for (int i = 0; i < SYNTH_VOICES; i++) CHECK(!g_voices[i].active);

    g_volume = 0;
    synth_note(69, 127);
    synth_render(out, 4800);
    CHECK(peak(out, 4800) == 0);
    if (failures == 0) printf("instrument synth tests passed\n");
    return failures != 0;
}
