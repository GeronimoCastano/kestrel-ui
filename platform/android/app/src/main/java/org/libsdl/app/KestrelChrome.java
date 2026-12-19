package org.libsdl.app;

import android.app.Activity;
import android.os.Build;
import android.view.View;
import android.view.Window;
import android.view.WindowInsetsController;

/**
 * Applies native system bar colors without changing the SDL surface. lightBars asks for the
 * light appearance: dark status and navigation icons, for a light bar color.
 */
public final class KestrelChrome {
    private KestrelChrome() {}

    public static void apply(final int statusColor, final int navigationColor, final boolean lightBars) {
        final Activity activity = SDLActivity.mSingleton;
        if (activity == null) return;
        activity.runOnUiThread(() -> {
            Window window = activity.getWindow();
            window.setStatusBarColor(statusColor);
            window.setNavigationBarColor(navigationColor);
            View decor = window.getDecorView();
            int flags = decor.getSystemUiVisibility();
            int light = View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR | View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
            flags = lightBars ? (flags | light) : (flags & ~light);
            decor.setSystemUiVisibility(flags);
            if (Build.VERSION.SDK_INT >= 30) {
                WindowInsetsController controller = window.getInsetsController();
                if (controller != null) {
                    int mask = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS |
                               WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
                    controller.setSystemBarsAppearance(lightBars ? mask : 0, mask);
                }
            }
        });
    }
}
