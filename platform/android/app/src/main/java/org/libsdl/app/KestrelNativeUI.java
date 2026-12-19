package org.libsdl.app;

import com.geronimocastano.kestrelui.R;
import android.app.AlertDialog;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.content.Context;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.os.Build;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.PopupWindow;
import android.graphics.drawable.ColorDrawable;
import com.google.android.material.bottomnavigation.BottomNavigationView;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

/** Native Material dialogs requested by the Kestrel engine. */
public final class KestrelNativeUI {
    private KestrelNativeUI() {}

    private static int waitFor(final CountDownLatch latch, final AtomicInteger result) {
        try {
            if (!latch.await(120, TimeUnit.SECONDS)) return -1;
        } catch (InterruptedException error) {
            Thread.currentThread().interrupt();
            return -1;
        }
        return result.get();
    }

    public static int alert(final String title, final String message, final String labels) {
        final CountDownLatch latch = new CountDownLatch(1);
        final AtomicInteger result = new AtomicInteger(-1);
        final String[] buttons = labels.split("\\|", -1);
        SDLActivity.mSingleton.runOnUiThread(() -> {
            MaterialAlertDialogBuilder builder = new MaterialAlertDialogBuilder(SDLActivity.mSingleton)
                .setTitle(title).setMessage(message)
                .setPositiveButton(buttons.length > 0 ? buttons[0] : "OK",
                    (dialog, which) -> { result.set(0); latch.countDown(); })
                .setOnCancelListener(dialog -> latch.countDown());
            if (buttons.length > 1) {
                builder.setNegativeButton(buttons[1],
                    (dialog, which) -> { result.set(1); latch.countDown(); });
            }
            builder.show();
        });
        return waitFor(latch, result);
    }

    public static int singleChoice(final String title, final String[] items, final int initial) {
        final CountDownLatch latch = new CountDownLatch(1);
        final AtomicInteger result = new AtomicInteger(-1);
        SDLActivity.mSingleton.runOnUiThread(() -> {
            MaterialAlertDialogBuilder builder = new MaterialAlertDialogBuilder(SDLActivity.mSingleton)
                .setTitle(title)
                .setSingleChoiceItems(items, initial, (dialog, which) -> result.set(which))
                .setPositiveButton("OK", (dialog, which) -> latch.countDown())
                .setNegativeButton("Cancel", (dialog, which) -> { result.set(-1); latch.countDown(); })
                .setOnCancelListener(dialog -> latch.countDown());
            builder.show();
        });
        return waitFor(latch, result);
    }

    private static BottomNavigationView tabBar;
    private static PopupWindow tabPopup;

    private static int tabIconForLabel(final String label) {
        if ("Home".equals(label)) return R.drawable.ic_tab_home;
        if ("Search".equals(label)) return R.drawable.ic_tab_search;
        if ("Your Library".equals(label)) return R.drawable.ic_tab_library;
        if ("Create".equals(label)) return R.drawable.ic_tab_create;
        if ("Chats".equals(label)) return R.drawable.ic_tab_chats;
        if ("Calls".equals(label)) return R.drawable.ic_tab_calls;
        if ("You".equals(label)) return R.drawable.ic_tab_you;
        return android.R.drawable.ic_menu_compass;
    }

    public static boolean tabbarShow(final String[] labels, final int selected) {
        if (SDLActivity.mSingleton == null || labels.length == 0) return false;
        SDLActivity.mSingleton.runOnUiThread(() -> {
            tabBar = new BottomNavigationView(SDLActivity.mSingleton);
            tabBar.setLabelVisibilityMode(BottomNavigationView.LABEL_VISIBILITY_LABELED);
            // Let the app's own dark or light surface show through; the Material pill stays.
            tabBar.setBackgroundColor(Color.TRANSPARENT);
            tabBar.setElevation(0f);
            ColorStateList tabColors = new ColorStateList(
                new int[][] { new int[] { android.R.attr.state_checked }, new int[] {} },
                new int[] { 0xFF4F7AFF, 0xFF8A8A8A });
            tabBar.setItemIconTintList(tabColors);
            tabBar.setItemTextColor(tabColors);
            tabBar.setItemActiveIndicatorColor(ColorStateList.valueOf(0x334F7AFF));
            for (int i = 0; i < labels.length; i++) {
                android.view.MenuItem item = tabBar.getMenu().add(0, i, i, labels[i]);
                item.setIcon(tabIconForLabel(labels[i]));
            }
            if (selected >= 0 && selected < labels.length) tabBar.setSelectedItemId(selected);
            tabBar.setOnItemSelectedListener(item ->
                { return tabbarSelect(item.getItemId()); });
            if (tabPopup != null) tabPopup.dismiss();
            tabPopup = new PopupWindow(tabBar, ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, false);
            // Persistent navigation must not intercept taps in the SDL surface.
            tabPopup.setTouchable(true);
            tabPopup.setFocusable(false);
            tabPopup.setBackgroundDrawable(new ColorDrawable(0));
            tabPopup.setOutsideTouchable(false);
            tabPopup.showAtLocation(SDLActivity.mSingleton.getWindow().getDecorView(),
                Gravity.BOTTOM, 0, 0);
        });
        return true;
    }

    private static boolean tabbarSelect(int index) {
        KestrelAccessibility.nativeActivate(1000 + index);
        return true;
    }

    public static void tabbarHide() {
        if (SDLActivity.mSingleton == null) return;
        SDLActivity.mSingleton.runOnUiThread(() -> {
            if (tabPopup != null) {
                tabPopup.dismiss();
                tabPopup = null;
            }
            tabBar = null;
        });
    }

    public static int tabbarHeight() {
        if (tabBar == null) return 0;
        // Kestrel layout units are points, the same as iOS's tabbarHeight; Android's
        // View.getHeight() is in physical pixels, so convert through the display density.
        float density = tabBar.getResources().getDisplayMetrics().density;
        return density > 0.0f ? Math.round(tabBar.getHeight() / density) : tabBar.getHeight();
    }

    public static boolean haptic(final int style) {
        if (SDLActivity.mSingleton == null) return false;
        android.os.Vibrator vibrator;
        if (Build.VERSION.SDK_INT >= 31) {
            android.os.VibratorManager manager = (android.os.VibratorManager)
                SDLActivity.mSingleton.getSystemService(Context.VIBRATOR_MANAGER_SERVICE);
            vibrator = manager != null ? manager.getDefaultVibrator() : null;
        } else {
            vibrator = (android.os.Vibrator)
                SDLActivity.mSingleton.getSystemService(Context.VIBRATOR_SERVICE);
        }
        if (vibrator == null || !vibrator.hasVibrator()) return false;
        long duration = style == 1 ? 10 : style == 2 ? 18 : style == 3 ? 28 : 24;
        vibrator.vibrate(android.os.VibrationEffect.createOneShot(duration,
            android.os.VibrationEffect.DEFAULT_AMPLITUDE));
        return true;
    }

    public static boolean notify(final String title, final String body) {
        if (Build.VERSION.SDK_INT >= 33
                && SDLActivity.mSingleton.checkSelfPermission("android.permission.POST_NOTIFICATIONS")
                   != PackageManager.PERMISSION_GRANTED) {
            SDLActivity.mSingleton.requestPermissions(
                new String[]{"android.permission.POST_NOTIFICATIONS"}, 7401);
            return false;
        }
        NotificationManager manager =
            (NotificationManager)SDLActivity.mSingleton.getSystemService(Context.NOTIFICATION_SERVICE);
        if (manager == null) return false;
        if (Build.VERSION.SDK_INT >= 26) {
            NotificationChannel channel = new NotificationChannel("kestrel", "Kestrel",
                NotificationManager.IMPORTANCE_DEFAULT);
            manager.createNotificationChannel(channel);
        }
        Notification.Builder builder = Build.VERSION.SDK_INT >= 26
            ? new Notification.Builder(SDLActivity.mSingleton, "kestrel")
            : new Notification.Builder(SDLActivity.mSingleton);
        builder.setSmallIcon(android.R.drawable.ic_dialog_info)
               .setContentTitle(title)
               .setContentText(body)
               .setAutoCancel(true);
        manager.notify((int)(System.currentTimeMillis() & 0x7fffffff), builder.build());
        return true;
    }

    public static int toggle(final String title, final String message, final boolean initial) {
        final CountDownLatch latch = new CountDownLatch(1);
        final AtomicInteger result = new AtomicInteger(-1);
        final boolean[] checked = {initial};
        SDLActivity.mSingleton.runOnUiThread(() -> {
            com.google.android.material.materialswitch.MaterialSwitch toggle =
                new com.google.android.material.materialswitch.MaterialSwitch(SDLActivity.mSingleton);
            toggle.setText("Enabled");
            toggle.setChecked(checked[0]);
            int padding = (int)(24 * SDLActivity.mSingleton.getResources().getDisplayMetrics().density);
            toggle.setPadding(padding, padding, padding, padding);
            MaterialAlertDialogBuilder builder = new MaterialAlertDialogBuilder(SDLActivity.mSingleton)
                .setTitle(title).setMessage(message)
                .setView(toggle)
                .setPositiveButton("OK", (dialog, which) -> {
                    result.set(toggle.isChecked() ? 1 : 0);
                    latch.countDown();
                })
                .setNegativeButton("Cancel", (dialog, which) -> latch.countDown())
                .setOnCancelListener(dialog -> latch.countDown());
            builder.show();
        });
        return waitFor(latch, result);
    }
}
