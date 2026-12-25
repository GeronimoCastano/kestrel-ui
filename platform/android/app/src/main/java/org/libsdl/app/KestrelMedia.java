package org.libsdl.app;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.Icon;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaMetadata;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import com.geronimocastano.kestrelui.R;

/**
 * The lock screen, the media controls and the headset keys for the Kestrel engine (engine/src/media/now_android.c).
 * While something shows there, this service keeps the app awake behind other apps. Packaging declares it only
 * for an app that uses Player.nowPlaying; without it the controls work while the app is open. Everything here runs on
 * the main thread.
 */
public final class KestrelMedia extends Service {
    private static final int PLAY = 0, PAUSE = 1, NEXT = 3, PREVIOUS = 4, SEEK = 5, MOVE = 6; // KUI_NOW_ in now.h
    private static final String CHANNEL = "kestrel.media";
    private static final int NOTICE = 0x6b75;
    private static final long REST = 10 * 60 * 1000; // paused this long, the app no longer asks to stay awake

    private static native void nativeCommand(int command, double seconds);

    private static final Handler main = new Handler(Looper.getMainLooper());
    private static MediaSession session;
    private static KestrelMedia running;
    private static Notification notice, latest;
    private static AudioFocusRequest focus;
    private static boolean returns; // the sound comes back when another app's short sound is over
    private static String title = "", artist = "", coverFile = "";
    private static Bitmap cover;
    private static boolean skips, playing, front;

    /** The controls stay, and Android may put the paused app to sleep. */
    private static final Runnable rest = () -> {
        if (running == null || playing) return;
        running.stopForeground(STOP_FOREGROUND_DETACH);
        front = false;
    };

    /** The headphones came out, and nobody wants the sound from the speaker. */
    private static final BroadcastReceiver unplugged = new BroadcastReceiver() {
        @Override public void onReceive(Context context, Intent intent) { nativeCommand(PAUSE, 0); }
    };

    /** Whether packaging allowed the app to play on behind other apps. */
    static boolean stays() {
        Context context = SDL.getContext();
        if (context == null) return false;
        try {
            context.getPackageManager().getServiceInfo(new ComponentName(context, KestrelMedia.class), 0);
            return true;
        } catch (PackageManager.NameNotFoundException none) {
            return false;
        }
    }

    static void show(String title, String artist, String album, String cover, boolean skips, boolean playing,
                     double position, double duration, double rate, boolean words) {
        main.post(() -> {
            Context context = SDL.getContext();
            if (context == null) return;
            if (session == null) begin(context);
            if (words) {
                KestrelMedia.title = title;
                KestrelMedia.artist = artist;
                if (!cover.equals(coverFile)) KestrelMedia.cover = read(cover);
                coverFile = cover;
            }
            KestrelMedia.skips = skips;
            MediaMetadata.Builder about = new MediaMetadata.Builder()
                .putString(MediaMetadata.METADATA_KEY_TITLE, KestrelMedia.title)
                .putString(MediaMetadata.METADATA_KEY_ARTIST, KestrelMedia.artist)
                .putString(MediaMetadata.METADATA_KEY_ALBUM, album)
                .putLong(MediaMetadata.METADATA_KEY_DURATION, duration > 0 ? (long) (duration * 1000) : -1);
            if (KestrelMedia.cover != null) about.putBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART, KestrelMedia.cover);
            session.setMetadata(about.build());
            long can = PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE | PlaybackState.ACTION_PLAY_PAUSE | PlaybackState.ACTION_STOP;
            if (duration > 0) can |= PlaybackState.ACTION_SEEK_TO | PlaybackState.ACTION_FAST_FORWARD | PlaybackState.ACTION_REWIND;
            if (skips) can |= PlaybackState.ACTION_SKIP_TO_NEXT | PlaybackState.ACTION_SKIP_TO_PREVIOUS;
            session.setPlaybackState(new PlaybackState.Builder().setActions(can)
                .setState(playing ? rate > 0 ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_BUFFERING : PlaybackState.STATE_PAUSED,
                    (long) (position * 1000), (float) rate).build());
            session.setActive(true);
            if (playing && !KestrelMedia.playing) listen(context);
            boolean changed = words || playing != KestrelMedia.playing || notice == null;
            KestrelMedia.playing = playing;
            if (changed && stays()) publish(context);
        });
    }

    static void hide() {
        main.post(() -> {
            if (session == null) return;
            Context context = SDL.getContext();
            session.setActive(false);
            session.release();
            session = null;
            notice = null;
            playing = false;
            returns = false;
            if (context != null) {
                context.unregisterReceiver(unplugged);
                if (focus != null) context.getSystemService(AudioManager.class).abandonAudioFocusRequest(focus);
            }
            focus = null;
            main.removeCallbacks(rest);
            if (running != null) {
                running.stopForeground(STOP_FOREGROUND_REMOVE);
                running.stopSelf();
            }
            if (context != null) context.getSystemService(NotificationManager.class).cancel(NOTICE);
            front = false;
        });
    }

    private static void begin(Context context) {
        session = new MediaSession(context, "kestrel");
        session.setSessionActivity(open(context));
        session.setCallback(new MediaSession.Callback() {
            @Override public void onPlay() { nativeCommand(PLAY, 0); }
            @Override public void onPause() { returns = false; nativeCommand(PAUSE, 0); }
            @Override public void onStop() { returns = false; nativeCommand(PAUSE, 0); }
            @Override public void onSkipToNext() { nativeCommand(NEXT, 0); }
            @Override public void onSkipToPrevious() { nativeCommand(PREVIOUS, 0); }
            @Override public void onFastForward() { nativeCommand(MOVE, 15); }
            @Override public void onRewind() { nativeCommand(MOVE, -15); }
            @Override public void onSeekTo(long at) { nativeCommand(SEEK, at / 1000.0); }
        }, main);
        context.registerReceiver(unplugged, new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY));
    }

    /** One app sounds at a time. A call or a message from the navigation pauses this one for a while. */
    private static void listen(Context context) {
        if (focus == null) {
            focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
                    .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
                .setOnAudioFocusChangeListener(change -> {
                    if (change == AudioManager.AUDIOFOCUS_GAIN) {
                        if (returns) nativeCommand(PLAY, 0);
                        returns = false;
                    } else if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) {
                        returns = change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT && playing;
                        nativeCommand(PAUSE, 0);
                    }
                }, main).build();
        }
        if (context.getSystemService(AudioManager.class).requestAudioFocus(focus) == AudioManager.AUDIOFOCUS_REQUEST_FAILED)
            nativeCommand(PAUSE, 0);
    }

    /** No larger than the lock screen needs. */
    private static Bitmap read(String file) {
        if (file.isEmpty()) return null;
        BitmapFactory.Options how = new BitmapFactory.Options();
        how.inJustDecodeBounds = true;
        BitmapFactory.decodeFile(file, how);
        how.inSampleSize = Math.max(1, Integer.highestOneBit(Math.max(1, Math.max(how.outWidth, how.outHeight) / 512)));
        how.inJustDecodeBounds = false;
        return BitmapFactory.decodeFile(file, how);
    }

    private static PendingIntent open(Context context) {
        return PendingIntent.getActivity(context, 0, new Intent(context, SDLActivity.class)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    }

    private static Notification.Action button(Context context, int picture, String name, int command) {
        PendingIntent press = PendingIntent.getService(context, command,
            new Intent(context, KestrelMedia.class).putExtra("command", command), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        return new Notification.Action.Builder(Icon.createWithResource("android", picture), name, press).build();
    }

    /** The notification that the lock screen and the quick settings turn into media controls. */
    private static void publish(Context context) {
        NotificationManager manager = context.getSystemService(NotificationManager.class);
        CharSequence name = context.getApplicationInfo().loadLabel(context.getPackageManager());
        NotificationChannel channel = new NotificationChannel(CHANNEL, name, NotificationManager.IMPORTANCE_LOW);
        channel.setShowBadge(false);
        manager.createNotificationChannel(channel);
        Notification.Builder made = new Notification.Builder(context, CHANNEL).setSmallIcon(R.drawable.kestrel_media)
            .setContentTitle(title).setContentText(artist).setLargeIcon(cover).setContentIntent(open(context)).setOngoing(playing)
            .setVisibility(Notification.VISIBILITY_PUBLIC).setCategory(Notification.CATEGORY_TRANSPORT)
            .setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE);
        // Android 13 and later draw the buttons from the session; these serve Android 12.
        if (skips) made.addAction(button(context, android.R.drawable.ic_media_previous, "Previous", PREVIOUS));
        made.addAction(playing ? button(context, android.R.drawable.ic_media_pause, "Pause", PAUSE)
            : button(context, android.R.drawable.ic_media_play, "Play", PLAY));
        if (skips) made.addAction(button(context, android.R.drawable.ic_media_next, "Next", NEXT));
        notice = made.setStyle(new Notification.MediaStyle().setMediaSession(session.getSessionToken())
            .setShowActionsInCompactView(skips ? new int[] {0, 1, 2} : new int[] {0})).build();
        main.removeCallbacks(rest);
        if (!playing) main.postDelayed(rest, REST);
        if (front || (running != null && !playing)) {
            manager.notify(NOTICE, notice);
            return;
        }
        latest = notice;
        // Android allows this while a person sees the app and right after they press one of the controls.
        try {
            context.startForegroundService(new Intent(context, KestrelMedia.class));
        } catch (IllegalStateException behind) {
            notice = null;
        }
    }

    @Override public int onStartCommand(Intent intent, int flags, int id) {
        running = this;
        // Android ends an app whose service starts without a notice, so one that is no longer wanted shows it too.
        if (latest != null) {
            startForeground(NOTICE, latest, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
            front = true;
        }
        int command = intent != null ? intent.getIntExtra("command", -1) : -1;
        if (command >= 0) nativeCommand(command, 0);
        if (session == null) {
            stopForeground(STOP_FOREGROUND_REMOVE);
            stopSelf();
        }
        return START_NOT_STICKY;
    }

    @Override public void onDestroy() {
        running = null;
        front = false;
        super.onDestroy();
    }

    @Override public IBinder onBind(Intent intent) { return null; }
}
