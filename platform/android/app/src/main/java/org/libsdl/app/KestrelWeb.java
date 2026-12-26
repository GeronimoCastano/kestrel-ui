package org.libsdl.app;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.Fragment;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Outline;
import android.net.Uri;
import android.net.http.SslError;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
import android.webkit.CookieManager;
import android.webkit.RenderProcessGoneDetail;
import android.webkit.SslErrorHandler;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebStorage;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;

/**
 * A page of the web for the Kestrel engine (engine/src/web/web_android.c): a WebView above the drawing of the
 * app, in a frame that cuts it at its corners and at the edge of a scroll container. Everything but `place`
 * and the fields runs on the thread of the interface.
 */
final class KestrelWeb {
    private static native void nativeTell(int id, int load, int state, boolean drawn, boolean back, boolean forward,
                                          byte[] title, byte[] address, byte[] problem);
    private static native void nativeShot(int id, int width, int height, ByteBuffer pixels);
    /** 0 stops an address, 1 opens it here and 2 is for the person's browser. */
    private static native int nativeStays(byte[] sites, byte[] address);

    private static final int LOADING = 0, READY = 1, FAILED = 2;
    private static final ArrayList<KestrelWeb> pages = new ArrayList<>();

    private final int id;
    private final byte[] sites;
    private FrameLayout frame;
    private WebView view;
    private int state = LOADING, load; /* `load` counts the calls of go and show */
    private boolean drawn, asked, began;
    private String problem = "", address = "";
    private float radius;

    volatile boolean focused;

    private KestrelWeb(int id, byte[] sites) {
        this.id = id;
        this.sites = sites;
    }

    /** Null when the device has no web view. */
    static KestrelWeb open(int id, byte[] sites, boolean remembers, boolean scripts) {
        Activity activity = SDLActivity.mSingleton;
        if (activity == null || WebView.getCurrentWebViewPackage() == null) return null;
        KestrelWeb made = new KestrelWeb(id, sites);
        activity.runOnUiThread(() -> made.make(activity, remembers, scripts));
        return made;
    }

    @SuppressLint("SetJavaScriptEnabled")
    private void make(Activity activity, boolean remembers, boolean scripts) {
        pages.add(this);
        if (remembers) activity.getSharedPreferences("kui-web", Context.MODE_PRIVATE).edit().putBoolean("remembers", true).apply();
        else if (pages.size() == 1) forget(activity);
        view = new WebView(activity);
        WebSettings settings = view.getSettings();
        settings.setJavaScriptEnabled(scripts);
        settings.setDomStorageEnabled(scripts);
        settings.setAllowFileAccess(false);
        settings.setAllowContentAccess(false);
        settings.setMixedContentMode(WebSettings.MIXED_CONTENT_NEVER_ALLOW);
        settings.setUseWideViewPort(true);
        settings.setLoadWithOverviewMode(true);
        view.setWebViewClient(new Guide());
        view.setWebChromeClient(new Chrome());
        /* A file to download is for the person's browser, which has a place for it. */
        view.setDownloadListener((url, agent, disposition, type, length) -> leave(url));
        view.setOnFocusChangeListener((at, has) -> focused = has);
        frame = new FrameLayout(activity) {
            /* A video in the page stops while the app is away. */
            @Override protected void onWindowVisibilityChanged(int now) {
                super.onWindowVisibilityChanged(now);
                if (view == null) return;
                if (now == VISIBLE) view.onResume(); else view.onPause();
            }
        };
        frame.setVisibility(View.INVISIBLE);
        frame.setClipToOutline(true);
        /* Above the layer that screen readers use, without the shadow that height gives. */
        frame.setElevation(1f);
        frame.setOutlineProvider(new ViewOutlineProvider() {
            @Override public void getOutline(View of, Outline outline) {
                outline.setRoundRect(0, 0, of.getWidth(), of.getHeight(), radius);
                outline.setAlpha(0f);
            }
        });
        /* The page loads before the app has placed it. In a view of one pixel it would lay itself out for that and
         * stay several times too large, so it starts with the size of the window. */
        ViewGroup content = activity.findViewById(android.R.id.content);
        frame.addView(view, new FrameLayout.LayoutParams(Math.max(content.getWidth(), 1), Math.max(content.getHeight(), 1)));
        content.addView(frame, new FrameLayout.LayoutParams(1, 1));
    }

    /**
     * The pages of an app share one store, so cookies can go only while no page of this app ever asked to keep
     * its own.
     */
    private static void forget(Activity activity) {
        if (activity.getSharedPreferences("kui-web", Context.MODE_PRIVATE).getBoolean("remembers", false)) return;
        CookieManager.getInstance().removeAllCookies(null);
        WebStorage.getInstance().deleteAllData();
    }

    private void post(Runnable work) {
        Activity activity = SDLActivity.mSingleton;
        if (activity != null) activity.runOnUiThread(() -> { if (view != null) work.run(); });
    }

    void close() {
        post(() -> {
            pages.remove(this);
            ((ViewGroup) frame.getParent()).removeView(frame);
            view.destroy();
            view = null;
            if (pages.isEmpty() && SDLActivity.mSingleton != null) forget(SDLActivity.mSingleton);
        });
    }

    private void begin() {
        load++;
        state = LOADING;
        problem = "";
        asked = true;
        began = false;
    }

    void go(byte[] to) {
        post(() -> { begin(); view.loadUrl(new String(to, StandardCharsets.UTF_8)); });
    }

    void show(byte[] html) {
        post(() -> { begin(); view.loadDataWithBaseURL(null, new String(html, StandardCharsets.UTF_8), "text/html", "UTF-8", null); });
    }

    void move(int step) {
        post(() -> {
            if (step < 0) view.goBack();
            else if (step > 0) view.goForward();
            else view.reload();
        });
    }

    void blur() {
        /* The app may ask twice before this runs, and a field of the app has the focus the second time. */
        post(() -> { if (focused) { view.clearFocus(); SDLActivity.mSurface.requestFocus(); } });
    }

    /** `box` holds the place of the page and `part` what shows of it, in pixels: x, y, width and height. */
    void place(boolean shown, int[] box, int[] part, float corner) {
        post(() -> {
            frame.setVisibility(shown ? View.VISIBLE : View.INVISIBLE);
            if (!shown) return;
            size(frame, part[2], part[3]);
            frame.setX(part[0]);
            frame.setY(part[1]);
            size(view, box[2], box[3]);
            view.setX(box[0] - part[0]);
            view.setY(box[1] - part[1]);
            if (radius != corner) { radius = corner; frame.invalidateOutline(); }
        });
    }

    private static void size(View of, int width, int height) {
        ViewGroup.LayoutParams now = of.getLayoutParams();
        if (now.width == width && now.height == height) return;
        now.width = width;
        now.height = height;
        of.setLayoutParams(now);
    }

    void shoot() {
        post(() -> {
            int width = view.getWidth(), height = view.getHeight();
            if (width < 1 || height < 1) return;
            Bitmap picture = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
            Canvas canvas = new Canvas(picture);
            canvas.translate(-view.getScrollX(), -view.getScrollY());
            view.draw(canvas);
            ByteBuffer pixels = ByteBuffer.allocateDirect(width * height * 4);
            picture.copyPixelsToBuffer(pixels);
            picture.recycle();
            nativeShot(id, width, height, pixels);
        });
    }

    private void tell() {
        if (view == null) return;
        String title = view.getTitle(), now = view.getUrl();
        if (now != null) address = now.startsWith("about:") || now.startsWith("data:") ? "" : now;
        nativeTell(id, load, state, drawn, view.canGoBack(), view.canGoForward(), bytes(title == null || title.equals(now) ? "" : title),
            bytes(address), bytes(problem));
    }

    private static byte[] bytes(String text) { return text.getBytes(StandardCharsets.UTF_8); }

    private void fail(String why) {
        state = FAILED;
        problem = why;
        tell();
    }

    private static void leave(String to) {
        if (to.startsWith("https://") || to.startsWith("mailto:") || to.startsWith("tel:")) SDLActivity.openURL(to);
    }

    private final class Guide extends WebViewClient {
        @Override public boolean shouldOverrideUrlLoading(WebView of, WebResourceRequest request) {
            if (!request.isForMainFrame()) return false;
            String to = request.getUrl().toString();
            int answer = nativeStays(sites, bytes(to));
            if (answer == 1) return false;
            /* Only a click opens the browser: a page must not do that by itself. */
            if (answer == 2 && request.hasGesture() && !request.isRedirect()) SDLActivity.openURL(to);
            else if (asked) strayed(to);
            return true;
        }

        private void strayed(String to) {
            String host = Uri.parse(to).getHost();
            fail("The page went on to " + (host == null ? "another address" : host) + ", which is not among its sites");
        }

        /* Forms that a page sends come here without the question above. */
        @Override public void onPageStarted(WebView of, String to, Bitmap icon) {
            if (!to.startsWith("data:") && nativeStays(sites, bytes(to)) != 1) { of.stopLoading(); strayed(to); return; }
            began = true;
            state = LOADING;
            problem = "";
            tell();
        }

        @Override public void onPageCommitVisible(WebView of, String to) { drawn = true; asked = false; tell(); }

        @Override public void onPageFinished(WebView of, String to) {
            /* A page that gives way to another one finishes too. */
            if (began && state == LOADING) state = READY;
            tell();
        }

        @Override public void doUpdateVisitedHistory(WebView of, String to, boolean again) { tell(); }

        @Override public void onReceivedError(WebView of, WebResourceRequest request, WebResourceError error) {
            if (request.isForMainFrame()) fail(error.getDescription().toString());
        }

        @Override public void onReceivedSslError(WebView of, SslErrorHandler handler, SslError error) {
            handler.cancel();
            if (error.getUrl().equals(of.getUrl()) || asked) fail("The site did not prove who it is");
        }

        @Override public boolean onRenderProcessGone(WebView of, RenderProcessGoneDetail detail) {
            fail("The page stopped working");
            close();
            return true;
        }
    }

    /* A page gets neither the camera nor the microphone nor the place of the device: the base class says no. */
    private final class Chrome extends WebChromeClient {
        @Override public void onReceivedTitle(WebView of, String title) { tell(); }

        @Override public boolean onShowFileChooser(WebView of, ValueCallback<Uri[]> answer, FileChooserParams wanted) {
            Activity activity = SDLActivity.mSingleton;
            if (activity == null) return false;
            Choice choice = new Choice();
            choice.answer = answer;
            choice.wanted = wanted;
            activity.getFragmentManager().beginTransaction().add(choice, "kui-web-files").commitAllowingStateLoss();
            return true;
        }
    }

    /** Asks for the files of a form. */
    public static final class Choice extends Fragment {
        private static final int REQUEST = 7102;
        private ValueCallback<Uri[]> answer;
        private WebChromeClient.FileChooserParams wanted;

        @Override public void onCreate(Bundle saved) {
            super.onCreate(saved);
            if (wanted == null) { end(null); return; }
            try {
                startActivityForResult(wanted.createIntent(), REQUEST);
            } catch (ActivityNotFoundException none) {
                end(null);
            }
        }

        @Override public void onActivityResult(int request, int result, Intent data) {
            if (request == REQUEST) end(WebChromeClient.FileChooserParams.parseResult(result, data));
        }

        private void end(Uri[] files) {
            if (answer != null) answer.onReceiveValue(files);
            answer = null;
            getFragmentManager().beginTransaction().remove(this).commitAllowingStateLoss();
        }
    }
}
