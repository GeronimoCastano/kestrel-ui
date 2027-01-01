package org.libsdl.app;

import android.Manifest;
import android.app.Activity;
import android.app.AlarmManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import com.geronimocastano.kestrelui.R;
import java.util.Calendar;
import java.util.Map;
import org.json.JSONException;
import org.json.JSONObject;

/**
 * Notifications for the Kestrel engine (engine/src/platform/system_android.c). A message for later waits
 * with the system, which wakes this class even when the app is closed. Android forgets its alarms when the
 * device restarts, so the messages also stay in the app's preferences.
 */
public final class KestrelNotices extends BroadcastReceiver {
    private static final String STORE = "kestrel.notices", CHANNEL = "kestrel", KEY = "key";
    private static final String REFUSED = "notifications are turned off for this app in the system's settings";

    /** Shows a message at a time in Unix seconds, or now for 0, and again every so many days unless they are 0. Returns why it could not, or an empty text. */
    public static String send(String key, String title, String body, String link, long at, int days) {
        final Activity activity = SDLActivity.mSingleton;
        if (activity == null) return "the app has no window";
        final JSONObject notice = new JSONObject();
        try {
            notice.put("title", title).put("body", body).put("link", link).put("at", at).put("days", days);
        } catch (JSONException impossible) {
            return "the notification has no text";
        }
        if (Build.VERSION.SDK_INT >= 33 && !allowed(activity)) {
            SharedPreferences store = store(activity);
            /* Android shows its question twice at most and then refuses without one. */
            if (store.getBoolean("", false) && !activity.shouldShowRequestPermissionRationale(Manifest.permission.POST_NOTIFICATIONS))
                return REFUSED;
            store.edit().putBoolean("", true).apply();
            KestrelSystem.askToNotify(() -> accept(activity, key, notice), () -> {});
            return "";
        }
        NotificationManager manager = activity.getSystemService(NotificationManager.class);
        if (!manager.areNotificationsEnabled()) return REFUSED;
        accept(activity, key, notice);
        return "";
    }

    /** Answers "yes", "no" or "open", and puts the question to the person first when `ask` says so. */
    public static void allowed(int id, boolean ask) {
        final Activity activity = SDLActivity.mSingleton;
        if (activity == null) {
            KestrelSystem.nativeAnswer(id, KestrelSystem.GIVEN, "no");
            return;
        }
        if (allowed(activity)) {
            boolean on = activity.getSystemService(NotificationManager.class).areNotificationsEnabled();
            KestrelSystem.nativeAnswer(id, KestrelSystem.GIVEN, on ? "yes" : "no");
            return;
        }
        SharedPreferences store = store(activity);
        boolean settled = store.getBoolean("", false)
            && !activity.shouldShowRequestPermissionRationale(Manifest.permission.POST_NOTIFICATIONS);
        if (settled || !ask) {
            KestrelSystem.nativeAnswer(id, KestrelSystem.GIVEN, settled ? "no" : "open");
            return;
        }
        store.edit().putBoolean("", true).apply();
        KestrelSystem.askToNotify(() -> KestrelSystem.nativeAnswer(id, KestrelSystem.GIVEN, "yes"),
            () -> KestrelSystem.nativeAnswer(id, KestrelSystem.GIVEN, "no"));
    }

    public static void cancel(String key) {
        Context context = SDLActivity.mSingleton;
        if (context == null) return;
        store(context).edit().remove(KEY + key).apply();
        context.getSystemService(AlarmManager.class).cancel(alarm(context, key));
        context.getSystemService(NotificationManager.class).cancel(key, 0);
    }

    static boolean allowed(Context context) {
        return Build.VERSION.SDK_INT < 33
            || context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED;
    }

    private static SharedPreferences store(Context context) {
        return context.getSharedPreferences(STORE, Context.MODE_PRIVATE);
    }

    private static void accept(Context context, String key, JSONObject notice) {
        if (notice.optLong("at") == 0) {
            cancel(key);
            show(context, key, notice);
            return;
        }
        store(context).edit().putString(KEY + key, notice.toString()).apply();
        schedule(context, key, notice);
    }

    /** Android may move the moment by some minutes to save power. The exact alarms need a permission of their own. */
    private static void schedule(Context context, String key, JSONObject notice) {
        context.getSystemService(AlarmManager.class)
            .setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, notice.optLong("at") * 1000, alarm(context, key));
    }

    /** The key is part of the address, because Android tells alarms apart by it. */
    private static PendingIntent alarm(Context context, String key) {
        Intent intent = new Intent(context, KestrelNotices.class).setData(new Uri.Builder().scheme("kestrel").path(key).build())
            .putExtra(KEY, key);
        return PendingIntent.getBroadcast(context, 0, intent, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    }

    @Override public void onReceive(Context context, Intent intent) {
        String key = intent.getStringExtra(KEY);
        if (key != null) {
            due(context, key);
            return;
        }
        /* The device started, or the app has a new version. A time that passed meanwhile shows now. */
        for (Map.Entry<String, ?> kept : store(context).getAll().entrySet()) {
            if (!kept.getKey().startsWith(KEY)) continue;
            JSONObject notice = read(kept.getValue());
            if (notice != null) schedule(context, kept.getKey().substring(KEY.length()), notice);
        }
    }

    private static void due(Context context, String key) {
        JSONObject notice = read(store(context).getString(KEY + key, null));
        store(context).edit().remove(KEY + key).apply();
        if (notice == null) return;
        show(context, key, notice);
        int days = notice.optInt("days");
        if (days == 0) return;
        /* The calendar keeps the time of day when the clocks change. */
        Calendar next = Calendar.getInstance();
        next.setTimeInMillis(notice.optLong("at") * 1000);
        do next.add(Calendar.DATE, days); while (next.getTimeInMillis() <= System.currentTimeMillis());
        try {
            accept(context, key, notice.put("at", next.getTimeInMillis() / 1000));
        } catch (JSONException impossible) {
            /* A number always fits. */
        }
    }

    private static JSONObject read(Object text) {
        try {
            return text instanceof String ? new JSONObject((String) text) : null;
        } catch (JSONException damaged) {
            return null;
        }
    }

    /** The system lists the channel in the app's settings, under the app's own name. */
    static void channel(Context context) {
        CharSequence name = context.getApplicationInfo().loadLabel(context.getPackageManager());
        context.getSystemService(NotificationManager.class)
            .createNotificationChannel(new NotificationChannel(CHANNEL, name, NotificationManager.IMPORTANCE_DEFAULT));
    }

    /** A message from a server that came while the app is in front. */
    static void arrived(Context context, String key, String title, String body, String link) {
        JSONObject notice = new JSONObject();
        try {
            notice.put("title", title != null ? title : "").put("body", body != null ? body : "").put("link", link != null ? link : "");
        } catch (JSONException impossible) {
            return;
        }
        show(context, key, notice);
    }

    private static void show(Context context, String key, JSONObject notice) {
        NotificationManager manager = context.getSystemService(NotificationManager.class);
        channel(context);
        Intent open = new Intent(context, SDLActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        String link = notice.optString("link");
        if (!link.isEmpty()) open.setData(Uri.parse(link));
        PendingIntent tap = PendingIntent.getActivity(context, key.hashCode(), open,
            PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        String body = notice.optString("body");
        manager.notify(key, 0, new Notification.Builder(context, CHANNEL)
            .setSmallIcon(R.drawable.kestrel_notice)
            .setContentTitle(notice.optString("title"))
            .setContentText(body)
            .setStyle(new Notification.BigTextStyle().bigText(body))
            .setContentIntent(tap)
            .setAutoCancel(true)
            .build());
    }
}
