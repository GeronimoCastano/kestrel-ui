package org.libsdl.app;

import android.app.NotificationManager;
import android.content.Context;
import com.google.firebase.FirebaseApp;
import com.google.firebase.messaging.FirebaseMessaging;
import com.google.firebase.messaging.FirebaseMessagingService;
import com.google.firebase.messaging.RemoteMessage;
import java.nio.charset.StandardCharsets;

/**
 * Firebase Cloud Messaging for the Kestrel engine (engine/src/push/push_android.c). Only an app that uses kui.push
 * has this class and the library. Firebase shows a message itself while the app is behind others or closed; in
 * front it hands the message over, and the app shows it as one of its own.
 */
public final class KestrelPush extends FirebaseMessagingService {
    private static final int ON = 3, REFUSED = 4, FAILED = 5;
    /** Whether the app wants its address, so that nothing arrives for an app that has closed its own. */
    private static volatile boolean wanted;

    static native void nativeTell(int state, byte[] token, byte[] why);

    public static void open() {
        Context context = SDLActivity.mSingleton;
        if (context != null && KestrelNotices.allowed(context) && enabled(context)) enlist(context);
    }

    public static void ask() {
        final Context context = SDLActivity.mSingleton;
        if (context == null) return;
        if (KestrelNotices.allowed(context)) answered(context);
        else KestrelSystem.askToNotify(() -> answered(context), () -> tell(REFUSED, "", ""));
    }

    public static void close() {
        wanted = false;
        Context context = SDLActivity.mSingleton;
        if (context == null || FirebaseApp.getApps(context).isEmpty()) return;
        FirebaseMessaging.getInstance().setAutoInitEnabled(false);
        FirebaseMessaging.getInstance().unregister();
    }

    private static void answered(Context context) {
        if (enabled(context)) enlist(context); else tell(REFUSED, "", "");
    }

    private static boolean enabled(Context context) {
        return context.getSystemService(NotificationManager.class).areNotificationsEnabled();
    }

    private static void enlist(Context context) {
        if (FirebaseApp.getApps(context).isEmpty()) {
            tell(FAILED, "", "This app was packaged without APP_FIREBASE, the file google-services.json of its Firebase project.");
            return;
        }
        wanted = true;
        KestrelNotices.channel(context);
        FirebaseMessaging.getInstance().setAutoInitEnabled(true);
        // The address arrives in onRegistered.
        FirebaseMessaging.getInstance().register().addOnFailureListener(problem -> {
            if (wanted) tell(FAILED, "", reason(problem));
        });
    }

    /** Google's own words are codes such as SERVICE_NOT_AVAILABLE. */
    private static String reason(Exception problem) {
        String text = problem != null ? String.valueOf(problem.getMessage()) : "";
        if (text.contains("SERVICE_NOT_AVAILABLE")) return "Google's service for messages cannot be reached. Try again later.";
        if (text.contains("MISSING_INSTANCEID_SERVICE")) return "This device has no Google Play services, which bring the messages.";
        return "Google gave this app no address: " + text;
    }

    private static void tell(int state, String token, String why) {
        nativeTell(state, token.getBytes(StandardCharsets.UTF_8), why.getBytes(StandardCharsets.UTF_8));
    }

    @Override public void onRegistered(String installation) {
        if (wanted) tell(ON, installation, "");
    }

    @Override public void onMessageReceived(RemoteMessage message) {
        RemoteMessage.Notification shown = message.getNotification();
        if (shown == null) return;
        String link = message.getData().get("link"), key = shown.getTag();
        KestrelNotices.arrived(this, key != null ? key : String.valueOf(message.getMessageId()), shown.getTitle(), shown.getBody(), link);
    }
}
