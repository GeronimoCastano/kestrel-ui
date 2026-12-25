package org.libsdl.app;

import android.graphics.ImageFormat;
import android.media.AudioAttributes;
import android.media.Image;
import android.media.ImageReader;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import android.media.MediaPlayer;
import android.media.PlaybackParams;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.PowerManager;

import java.nio.ByteBuffer;

/**
 * Video and sound for the Kestrel engine (engine/src/media/player_android.c). MediaPlayer decodes, streams and
 * plays the sound, and its pictures go to an ImageReader, whose planes the engine reads. MediaPlayer lives on
 * a thread of its own; the engine's thread reads the fields.
 */
final class KestrelPlayer {
    private static native void nativeWoke();

    private static HandlerThread thread;

    private final Handler handler;
    private final String address;
    private MediaPlayer player;
    private ImageReader reader;
    private Image image;
    private boolean prepared, wanted, begun;
    private float speed = 1f, volume = 1f;

    volatile boolean ready, playing, waiting, seeking, ended;
    volatile int seeks;
    volatile int width, height, turn, loaded;
    volatile double duration, frameMs;
    volatile String problem = "";
    private volatile int pictures;

    private KestrelPlayer(String address) {
        this.address = address;
        synchronized (KestrelPlayer.class) {
            if (thread == null) {
                thread = new HandlerThread("kui-player");
                thread.start();
            }
        }
        handler = new Handler(thread.getLooper());
    }

    static KestrelPlayer open(String address) {
        KestrelPlayer made = new KestrelPlayer(address);
        made.handler.post(made::load);
        return made;
    }

    private void fail(String why) {
        if (problem.isEmpty()) problem = why;
        nativeWoke();
    }

    /** MediaPlayer does not say how a phone held the camera, nor how fast the pictures follow each other. */
    private void look() {
        MediaExtractor extractor = new MediaExtractor();
        try {
            extractor.setDataSource(address);
            for (int i = 0; i < extractor.getTrackCount(); i++) {
                MediaFormat track = extractor.getTrackFormat(i);
                String kind = track.getString(MediaFormat.KEY_MIME);
                if (kind == null || !kind.startsWith("video/")) continue;
                if (track.containsKey(MediaFormat.KEY_ROTATION)) turn = track.getInteger(MediaFormat.KEY_ROTATION);
                if (track.containsKey(MediaFormat.KEY_FRAME_RATE)) frameMs = 1000.0 / Math.max(1, track.getInteger(MediaFormat.KEY_FRAME_RATE));
                return;
            }
        } catch (Exception unknown) {
            // A stream such as HLS has no tracks to read here. It is upright.
        } finally {
            extractor.release();
        }
    }

    private void load() {
        look();
        player = new MediaPlayer();
        player.setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).build());
        // The screen may go dark during a sound that plays behind other apps.
        if (KestrelMedia.stays()) player.setWakeMode(SDL.getContext(), PowerManager.PARTIAL_WAKE_LOCK);
        player.setOnErrorListener((p, what, extra) -> {
            fail(extra == MediaPlayer.MEDIA_ERROR_UNSUPPORTED ? "The system cannot play this kind of file"
                    : extra == MediaPlayer.MEDIA_ERROR_IO || extra == MediaPlayer.MEDIA_ERROR_TIMED_OUT ? "The film could not be loaded"
                    : "The system cannot play this");
            return true;
        });
        player.setOnVideoSizeChangedListener((p, w, h) -> resize(w, h));
        player.setOnBufferingUpdateListener((p, percent) -> loaded = percent);
        player.setOnInfoListener((p, what, extra) -> {
            if (what == MediaPlayer.MEDIA_INFO_BUFFERING_START) waiting = true;
            if (what == MediaPlayer.MEDIA_INFO_BUFFERING_END) waiting = false;
            nativeWoke();
            return false;
        });
        player.setOnCompletionListener(p -> {
            ended = true;
            playing = false;
            begun = false;
            nativeWoke();
        });
        player.setOnSeekCompleteListener(p -> {
            if (--seeks <= 0) {
                seeks = 0;
                seeking = false;
            }
            nativeWoke();
        });
        player.setOnPreparedListener(p -> {
            prepared = true;
            duration = Math.max(0, p.getDuration()) / 1000.0;
            p.setVolume(volume, volume);
            if (address.startsWith("/")) loaded = 100;
            ready = true;
            // The first picture of a paused film.
            if (!wanted) {
                seeks++;
                p.seekTo(0, MediaPlayer.SEEK_CLOSEST);
            }
            apply();
            nativeWoke();
        });
        try {
            player.setDataSource(address);
            player.prepareAsync();
        } catch (Exception e) {
            fail("The film could not be loaded");
        }
    }

    private void resize(int w, int h) {
        if (w <= 0 || h <= 0 || (reader != null && width == w && height == h)) return;
        width = w;
        height = h;
        boolean sideways = turn == 90 || turn == 270;
        ImageReader old = reader;
        reader = ImageReader.newInstance(sideways ? h : w, sideways ? w : h, ImageFormat.YUV_420_888, 3);
        reader.setOnImageAvailableListener(r -> {
            pictures++;
            nativeWoke();
        }, handler);
        player.setSurface(reader.getSurface());
        if (old != null) {
            synchronized (this) {
                if (image != null) image.close();
                image = null;
                old.close();
            }
        }
        nativeWoke();
    }

    private void apply() {
        if (!prepared || !problem.isEmpty()) return;
        try {
            if (wanted) {
                player.start();
                if (speed != 1f || begun) player.setPlaybackParams(new PlaybackParams().setSpeed(speed));
                begun = true;
            } else if (begun) {
                player.pause();
            }
            playing = wanted;
        } catch (IllegalStateException e) {
            fail("The system cannot play this");
        }
    }

    void play(boolean on) {
        handler.post(() -> {
            wanted = on;
            if (on) ended = false;
            apply();
            nativeWoke();
        });
    }

    void seek(double seconds) {
        seeking = true;
        ended = false;
        handler.post(() -> {
            if (!prepared) {
                seeking = false;
                return;
            }
            seeks++;
            player.seekTo((long) (seconds * 1000.0), MediaPlayer.SEEK_CLOSEST);
        });
    }

    void sound(float level) {
        handler.post(() -> {
            volume = level;
            if (prepared) player.setVolume(level, level);
        });
    }

    void rate(float rate) {
        handler.post(() -> {
            speed = rate;
            if (playing) apply();
        });
    }

    double position() {
        MediaPlayer p = player;
        if (!ready || p == null) return 0;
        if (ended) return duration;
        try {
            return p.getCurrentPosition() / 1000.0;
        } catch (IllegalStateException e) {
            return 0;
        }
    }

    boolean waits() {
        return pictures > 0;
    }

    /** The planes of the newest picture and {width, height, row and pixel strides of Y, U and V}, or null. */
    synchronized Object[] picture() {
        done();
        if (reader == null) return null;
        pictures = 0;
        try {
            image = reader.acquireLatestImage();
        } catch (IllegalStateException | UnsupportedOperationException e) {
            return null;
        }
        if (image == null) return null;
        Image.Plane[] planes = image.getPlanes();
        if (planes.length < 3) return null;
        android.graphics.Rect part = image.getCropRect();
        int[] shape = {part.left, part.top, part.width(), part.height(), planes[0].getRowStride(), planes[0].getPixelStride(),
                planes[1].getRowStride(), planes[1].getPixelStride(), planes[2].getRowStride(), planes[2].getPixelStride()};
        ByteBuffer y = planes[0].getBuffer(), u = planes[1].getBuffer(), v = planes[2].getBuffer();
        return new Object[] {shape, y, u, v};
    }

    synchronized void done() {
        if (image != null) image.close();
        image = null;
    }

    void close() {
        handler.post(() -> {
            if (player != null) player.release();
            player = null;
            prepared = false;
            ready = false;
            synchronized (this) {
                done();
                if (reader != null) reader.close();
                reader = null;
            }
        });
    }
}
