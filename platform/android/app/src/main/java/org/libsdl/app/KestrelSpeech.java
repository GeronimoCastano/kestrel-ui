package org.libsdl.app;

import android.content.Context;
import android.speech.tts.TextToSpeech;
import java.util.Locale;

/**
 * Reads text aloud for the Kestrel engine (engine/src/platform/speech_android.c). Android starts its speech service in the
 * background, so the text that comes before it is ready waits, and the last one counts.
 */
public final class KestrelSpeech {
    private static TextToSpeech speaker;
    private static boolean ready, failed;
    private static Runnable waiting;

    /** Returns false when no voice speaks the language. While the service starts, nobody knows yet and it returns true. */
    public static synchronized boolean say(String text, String language, float rate) {
        start();
        if (failed) return false;
        if (!ready) {
            waiting = () -> say(text, language, rate);
            return true;
        }
        if (!language.isEmpty() && speaker.setLanguage(Locale.forLanguageTag(language)) < TextToSpeech.LANG_AVAILABLE) return false;
        if (language.isEmpty()) speaker.setLanguage(Locale.getDefault());
        speaker.setSpeechRate(rate);
        return speaker.speak(text, TextToSpeech.QUEUE_FLUSH, null, "kestrel") == TextToSpeech.SUCCESS;
    }

    public static synchronized void stop() {
        waiting = null;
        if (ready) speaker.stop();
    }

    public static synchronized boolean hasVoice(String language) {
        start();
        return !failed && (!ready || language.isEmpty()
            || speaker.isLanguageAvailable(Locale.forLanguageTag(language)) >= TextToSpeech.LANG_AVAILABLE);
    }

    private static void start() {
        Context context = SDL.getContext();
        if (speaker == null && context != null) speaker = new TextToSpeech(context.getApplicationContext(), KestrelSpeech::started);
    }

    private static synchronized void started(int status) {
        ready = status == TextToSpeech.SUCCESS;
        failed = !ready;
        Runnable next = waiting;
        waiting = null;
        if (ready && next != null) next.run();
    }
}
