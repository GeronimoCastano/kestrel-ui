package org.libsdl.app;

import android.Manifest;
import android.app.Activity;
import android.app.Fragment;
import android.app.KeyguardManager;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.ImageDecoder;
import android.hardware.biometrics.BiometricManager;
import android.hardware.biometrics.BiometricPrompt;
import android.location.LocationManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.os.ext.SdkExtensions;
import android.print.PageRange;
import android.print.PrintAttributes;
import android.print.PrintDocumentAdapter;
import android.print.PrintDocumentInfo;
import android.print.PrintManager;
import android.provider.DocumentsContract;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import android.text.format.DateFormat;
import android.webkit.MimeTypeMap;
import androidx.core.content.FileProvider;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Calendar;
import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.UUID;

/** Sharing, photos, location and unlocking for the Kestrel engine (engine/src/platform/system_android.c). */
public final class KestrelSystem {
    static final int GIVEN = 0;
    private static final int CLOSED = 1, FAILED = 2;

    private KestrelSystem() {}

    static native void nativeAnswer(int id, int state, String text);
    static native void nativeOpened(String what);

    /** Shows or hides the clock and the battery. A swipe from the edge brings them back for a moment. */
    @SuppressWarnings("deprecation")
    public static void statusBar(boolean shown) {
        final Activity activity = SDLActivity.mSingleton;
        if (activity == null) return;
        activity.runOnUiThread(() -> {
            android.view.View page = activity.getWindow().getDecorView();
            if (android.os.Build.VERSION.SDK_INT < 30) {
                int hidden = android.view.View.SYSTEM_UI_FLAG_FULLSCREEN | android.view.View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY;
                int now = page.getSystemUiVisibility();
                page.setSystemUiVisibility(shown ? now & ~hidden : now | hidden);
                return;
            }
            android.view.WindowInsetsController bars = page.getWindowInsetsController();
            if (bars == null) return;
            bars.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            if (shown) bars.show(android.view.WindowInsets.Type.statusBars());
            else bars.hide(android.view.WindowInsets.Type.statusBars());
        });
    }

    /** The region, the first day of the week with 0 for Monday, and the hours of the clock, such as "DE 0 24". */
    public static String region() {
        Locale locale = Locale.getDefault();
        /* The language can stay with another region, as in "en-US-u-rg-dezzzz". */
        String chosen = locale.getUnicodeLocaleType("rg");
        String region = chosen != null && chosen.length() > 2 ? chosen.substring(0, 2).toUpperCase(Locale.ROOT) : locale.getCountry();
        return region + " " + (Calendar.getInstance().getFirstDayOfWeek() + 5) % 7 + " "
            + (DateFormat.is24HourFormat(SDL.getContext()) ? 24 : 12);
    }

    /** Offers text and files to other apps. Returns why it could not, or an empty text. */
    public static String share(String text, String files) {
        final Activity activity = SDLActivity.mSingleton;
        if (activity == null) return "the app has no window";
        ArrayList<Uri> uris = new ArrayList<>();
        try {
            clearShared(activity);
            for (String path : files.split("\n")) if (!path.isEmpty()) uris.add(offered(activity, new File(path)));
        } catch (IOException | IllegalArgumentException problem) {
            return "a file to share could not be read";
        }
        Intent intent = new Intent(uris.size() > 1 ? Intent.ACTION_SEND_MULTIPLE : Intent.ACTION_SEND);
        if (!text.isEmpty()) intent.putExtra(Intent.EXTRA_TEXT, text);
        intent.setType(uris.isEmpty() ? "text/plain" : typeOf(activity, uris));
        if (uris.size() == 1) intent.putExtra(Intent.EXTRA_STREAM, uris.get(0));
        else if (uris.size() > 1) intent.putParcelableArrayListExtra(Intent.EXTRA_STREAM, uris);
        if (!uris.isEmpty()) {
            /* The sheet shows a preview, and the chosen app may read these files and no others. */
            ClipData clip = ClipData.newUri(activity.getContentResolver(), "", uris.get(0));
            for (int i = 1; i < uris.size(); i++) clip.addItem(new ClipData.Item(uris.get(i)));
            intent.setClipData(clip);
            intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        }
        final Intent chooser = Intent.createChooser(intent, null);
        activity.runOnUiThread(() -> activity.startActivity(chooser));
        return "";
    }

    /** The paper that the dialog starts with. Its sizes are in 1/1000 inch, and those of the pages in 1/72. */
    private static PrintAttributes paper(double width, double height) {
        int across = (int) Math.round(Math.min(width, height) / 0.072), along = (int) Math.round(Math.max(width, height) / 0.072);
        PrintAttributes.MediaSize size = null;
        for (PrintAttributes.MediaSize known : new PrintAttributes.MediaSize[] {
                PrintAttributes.MediaSize.ISO_A3, PrintAttributes.MediaSize.ISO_A4, PrintAttributes.MediaSize.ISO_A5,
                PrintAttributes.MediaSize.NA_LETTER, PrintAttributes.MediaSize.NA_LEGAL})
            if (Math.abs(known.getWidthMils() - across) < 30 && Math.abs(known.getHeightMils() - along) < 30) size = known;
        if (size == null) size = new PrintAttributes.MediaSize("pages", "Pages", Math.max(across, 1), Math.max(along, 1));
        return new PrintAttributes.Builder().setMediaSize(width > height ? size.asLandscape() : size).build();
    }

    /** Shows the system's print dialog for a PDF. Returns why it could not, or an empty text. */
    public static String print(String title, int pages, double width, double height, byte[] pdf) {
        final Activity activity = SDLActivity.mSingleton;
        if (activity == null) return "the app has no window";
        PrintManager printer = activity.getSystemService(PrintManager.class);
        if (printer == null) return "this device cannot print";
        final String name = title.isEmpty() ? "Document" : title;
        activity.runOnUiThread(() -> printer.print(name, new PrintDocumentAdapter() {
            @Override
            public void onLayout(PrintAttributes before, PrintAttributes after, CancellationSignal stop,
                                 LayoutResultCallback callback, Bundle extras) {
                /* The pages have their size already, and the printer fits them on its paper. */
                callback.onLayoutFinished(new PrintDocumentInfo.Builder(name + ".pdf")
                    .setContentType(PrintDocumentInfo.CONTENT_TYPE_DOCUMENT).setPageCount(pages).build(), false);
            }

            @Override
            public void onWrite(PageRange[] ranges, ParcelFileDescriptor file, CancellationSignal stop, WriteResultCallback callback) {
                try (OutputStream out = new ParcelFileDescriptor.AutoCloseOutputStream(file)) {
                    out.write(pdf);
                    callback.onWriteFinished(new PageRange[] {PageRange.ALL_PAGES});
                } catch (IOException problem) {
                    callback.onWriteFailed(null);
                }
            }
        }, paper(width, height)));
        return "";
    }

    /** Puts a picture on the clipboard. The app that pastes may read this one file. */
    public static String copyImage(String path) {
        Activity activity = SDLActivity.mSingleton;
        if (activity == null) return "the app has no window";
        try {
            clearShared(activity);
            ClipData clip = ClipData.newUri(activity.getContentResolver(), "", offered(activity, new File(path)));
            activity.getSystemService(ClipboardManager.class).setPrimaryClip(clip);
            return "";
        } catch (IOException | RuntimeException problem) {
            return "the picture could not be copied";
        }
    }

    /** Writes the picture on the clipboard as a PNG file. */
    public static String pasteImage(String path) {
        Activity activity = SDLActivity.mSingleton;
        if (activity == null) return "the app has no window";
        ClipData clip = activity.getSystemService(ClipboardManager.class).getPrimaryClip();
        Uri uri = clip != null && clip.getItemCount() > 0 ? clip.getItemAt(0).getUri() : null;
        String none = "the clipboard has no picture";
        if (uri == null) return none;
        try {
            String type = activity.getContentResolver().getType(uri);
            if (type == null || !type.startsWith("image/")) return none;
            /* ImageDecoder turns a photo as its camera noted. */
            Bitmap picture = ImageDecoder.decodeBitmap(ImageDecoder.createSource(activity.getContentResolver(), uri),
                (decoder, info, source) -> decoder.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE));
            try (OutputStream out = Files.newOutputStream(new File(path).toPath())) {
                return picture.compress(Bitmap.CompressFormat.PNG, 100, out) ? "" : "the picture could not be saved";
            }
        } catch (IOException | RuntimeException problem) {
            return "the picture could not be read";
        }
    }

    private static File shared(Context context) { return new File(context.getCacheDir(), "shared"); }

    /** A copy in the one folder that other apps may read from, so the app's own files stay private. */
    private static Uri offered(Context context, File file) throws IOException {
        File folder = new File(shared(context), UUID.randomUUID().toString());
        if (!folder.mkdirs()) throw new IOException("no folder");
        File copy = new File(folder, file.getName());
        Files.copy(file.toPath(), copy.toPath(), StandardCopyOption.REPLACE_EXISTING);
        return FileProvider.getUriForFile(context, context.getPackageName() + ".files", copy);
    }

    /** Removes copies older than a day. The apps that got them have read them by now. */
    private static void clearShared(Context context) {
        File[] folders = shared(context).listFiles();
        if (folders == null) return;
        long yesterday = System.currentTimeMillis() - 24L * 60 * 60 * 1000;
        for (File folder : folders) {
            File[] files = folder.listFiles();
            if (files == null || folder.lastModified() > yesterday) continue;
            for (File file : files) file.delete();
            folder.delete();
        }
    }

    private static String typeOf(Context context, List<Uri> uris) {
        String shared = null;
        for (Uri uri : uris) {
            String type = context.getContentResolver().getType(uri);
            if (type == null) return "*/*";
            if (shared == null) shared = type;
            else if (!shared.equals(type)) {
                String kind = type.substring(0, type.indexOf('/') + 1);
                if (!shared.startsWith(kind)) return "*/*";
                shared = kind + "*";
            }
        }
        return shared == null ? "*/*" : shared;
    }

    public static boolean photos(int id, int limit) {
        return ask(new Question(id, limit, false));
    }

    /** Any file, from the device or from the cloud. `extensions` is "csv;txt", or empty for every kind. */
    public static boolean files(int id, String extensions, int limit) {
        Question question = new Question(id, limit, false);
        question.kinds = kindsOf(extensions);
        return ask(question);
    }

    /** Asks where a copy of the file goes. The file and its folder are removed afterwards. */
    public static boolean save(int id, String path) {
        Question question = new Question(id, 1, false);
        question.saving = new File(path);
        return ask(question);
    }

    /** The kinds that Android knows for these extensions, or every kind when it misses one of them. */
    private static String[] kindsOf(String extensions) {
        Set<String> kinds = new LinkedHashSet<>();
        for (String extension : extensions.split(";")) {
            String kind = MimeTypeMap.getSingleton().getMimeTypeFromExtension(extension.toLowerCase(Locale.ROOT));
            if (kind == null) return new String[]{"*/*"};
            kinds.add(kind);
            /* Apps disagree on the exact name for text: a CSV comes as four different kinds. */
            if (kind.startsWith("text/")) Collections.addAll(kinds, "text/*", "application/csv", "application/vnd.ms-excel");
        }
        return kinds.toArray(new String[0]);
    }

    public static boolean locate(int id) {
        return ask(new Question(id, 0, true));
    }

    /** Asks for a fingerprint, a face or the code of the screen lock. Returns why it cannot, or an empty text. */
    public static String unlock(int id, String reason) {
        final Activity activity = SDLActivity.mSingleton;
        if (activity == null) return "the app has no window";
        final int ways = BiometricManager.Authenticators.BIOMETRIC_STRONG | BiometricManager.Authenticators.DEVICE_CREDENTIAL;
        if (activity.checkSelfPermission(Manifest.permission.USE_BIOMETRIC) != PackageManager.PERMISSION_GRANTED)
            return "Package the app with a reason for asking, in APP_UNLOCK";
        if (!activity.getSystemService(KeyguardManager.class).isDeviceSecure()) return "Set a screen lock on this device first.";
        activity.runOnUiThread(() -> new BiometricPrompt.Builder(activity)
            .setTitle(activity.getApplicationInfo().loadLabel(activity.getPackageManager())).setSubtitle(reason)
            .setAllowedAuthenticators(ways).build()
            .authenticate(new CancellationSignal(), activity.getMainExecutor(), new BiometricPrompt.AuthenticationCallback() {
                @Override public void onAuthenticationSucceeded(BiometricPrompt.AuthenticationResult result) {
                    nativeAnswer(id, GIVEN, "yes");
                }
                @Override public void onAuthenticationError(int code, CharSequence why) {
                    boolean gaveUp = code == BiometricPrompt.BIOMETRIC_ERROR_USER_CANCELED || code == BiometricPrompt.BIOMETRIC_ERROR_CANCELED
                        || code == BiometricPrompt.BIOMETRIC_ERROR_TIMEOUT || code == BiometricPrompt.BIOMETRIC_ERROR_LOCKOUT
                        || code == BiometricPrompt.BIOMETRIC_ERROR_LOCKOUT_PERMANENT;
                    nativeAnswer(id, gaveUp ? CLOSED : FAILED, gaveUp || why == null ? "" : why.toString());
                }
            }));
        return "";
    }

    /** Asks for notifications and then runs what fits the answer. */
    static void askToNotify(Runnable agreed, Runnable refused) {
        Question question = new Question(0, 0, false);
        question.agreed = agreed;
        question.refused = refused;
        ask(question);
    }

    private static boolean ask(final Question question) {
        final Activity activity = SDLActivity.mSingleton;
        if (activity == null) return false;
        activity.runOnUiThread(() -> activity.getFragmentManager().beginTransaction()
            .add(question, null).commitAllowingStateLoss());
        return true;
    }

    /** One question to the system. It gets the answer in SDL's activity without a change there. */
    @SuppressWarnings("deprecation")
    public static final class Question extends Fragment {
        private static final int REQUEST = 7402;
        final int id, limit;
        final boolean place;
        private boolean asked, answered;
        private Runnable agreed, refused;
        /** The kinds of files to pick, or nothing for a question about something else. */
        private String[] kinds;
        /** The file whose copy the person places. */
        private File saving;

        Question(int id, int limit, boolean place) {
            this.id = id;
            this.limit = limit;
            this.place = place;
            setRetainInstance(true);
        }

        /** Android makes one again after it ended the app. Nobody waits for that one. */
        public Question() { this(0, 1, false); asked = true; }

        @Override public void onStart() {
            super.onStart();
            if (asked) return;
            asked = true;
            if (agreed != null) requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, REQUEST);
            else if (place) askForPlace();
            else if (kinds != null) askForFiles();
            else if (saving != null) askForTarget();
            else askForPhotos();
        }

        private void answer(int state, String text) {
            if (answered) return;
            answered = true;
            if (saving != null) {
                saving.delete();
                saving.getParentFile().delete();
            }
            if (id != 0) nativeAnswer(id, state, text);
            new Handler(Looper.getMainLooper()).post(() -> {
                if (getFragmentManager() != null)
                    getFragmentManager().beginTransaction().remove(this).commitAllowingStateLoss();
            });
        }

        private void askForPhotos() {
            boolean system = Build.VERSION.SDK_INT >= 33 || SdkExtensions.getExtensionVersion(Build.VERSION_CODES.R) >= 2;
            Intent intent;
            if (system) {
                intent = new Intent(MediaStore.ACTION_PICK_IMAGES).setType("image/*");
                if (limit > 1) intent.putExtra(MediaStore.EXTRA_PICK_IMAGES_MAX, Math.min(limit, MediaStore.getPickImagesMaxLimit()));
            } else {
                intent = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("image/*")
                    .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, limit > 1);
            }
            try {
                startActivityForResult(intent, REQUEST);
            } catch (RuntimeException problem) {
                answer(FAILED, "This device has no app that shows photos.");
            }
        }

        private void askForFiles() {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                .setType(kinds.length == 1 ? kinds[0] : "*/*").putExtra(Intent.EXTRA_ALLOW_MULTIPLE, limit > 1);
            if (kinds.length > 1) intent.putExtra(Intent.EXTRA_MIME_TYPES, kinds);
            try {
                startActivityForResult(intent, REQUEST);
            } catch (RuntimeException problem) {
                answer(FAILED, "This device has no app that shows files.");
            }
        }

        private void askForTarget() {
            String name = saving.getName();
            String kind = MimeTypeMap.getSingleton().getMimeTypeFromExtension(
                name.substring(name.lastIndexOf('.') + 1).toLowerCase(Locale.ROOT));
            Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                .setType(kind != null ? kind : "application/octet-stream").putExtra(Intent.EXTRA_TITLE, name);
            try {
                startActivityForResult(intent, REQUEST);
            } catch (RuntimeException problem) {
                answer(FAILED, "This device has no app that saves files.");
            }
        }

        /** The new document exists already, and is empty. */
        private void copyTo(Uri target) {
            final Context context = getActivity().getApplicationContext();
            new Thread(() -> {
                String problem = "";
                try (OutputStream out = context.getContentResolver().openOutputStream(target, "wt")) {
                    if (out == null) problem = "The file could not be written.";
                    else Files.copy(saving.toPath(), out);
                } catch (IOException | RuntimeException failed) {
                    problem = failed.getMessage() != null ? failed.getMessage() : "The file could not be written.";
                }
                if (!problem.isEmpty()) {
                    try {
                        DocumentsContract.deleteDocument(context.getContentResolver(), target);
                    } catch (IOException | RuntimeException ignored) { /* an empty document stays behind */ }
                }
                final String said = problem;
                new Handler(Looper.getMainLooper()).post(() -> answer(said.isEmpty() ? GIVEN : FAILED, said.isEmpty() ? "yes" : said));
            }, "kestrel-save").start();
        }

        @Override public void onActivityResult(int request, int result, Intent data) {
            if (request != REQUEST) return;
            if (saving != null) {
                if (result == Activity.RESULT_OK && data != null && data.getData() != null) copyTo(data.getData());
                else answer(CLOSED, "");
                return;
            }
            final List<Uri> uris = new ArrayList<>();
            if (result == Activity.RESULT_OK && data != null) {
                ClipData clip = data.getClipData();
                for (int i = 0; clip != null && i < clip.getItemCount() && uris.size() < limit; i++) uris.add(clip.getItemAt(i).getUri());
                if (uris.isEmpty() && data.getData() != null) uris.add(data.getData());
            }
            if (uris.isEmpty()) { answer(CLOSED, ""); return; }
            final Context context = getActivity().getApplicationContext();
            final String what = kinds != null ? "files" : "photos";
            /* A photo or a file may still come down from the cloud. */
            new Thread(() -> {
                File folder = new File(context.getCacheDir(), what + "-" + UUID.randomUUID());
                StringBuilder lines = new StringBuilder();
                for (int i = 0; i < uris.size(); i++) {
                    /* A folder for each, so two files with one name both keep it. */
                    File place = new File(folder, String.valueOf(i + 1));
                    place.mkdirs();
                    File copy = new File(place, nameOf(context, uris.get(i), kinds != null ? "file" : "photo.jpg"));
                    try (InputStream in = context.getContentResolver().openInputStream(uris.get(i))) {
                        if (in == null) continue;
                        Files.copy(in, copy.toPath());
                        if (lines.length() > 0) lines.append('\n');
                        lines.append(copy.getPath());
                    } catch (IOException | SecurityException ignored) { /* the ones that work still count */ }
                }
                final String found = lines.toString();
                new Handler(Looper.getMainLooper()).post(() ->
                    answer(found.isEmpty() ? FAILED : GIVEN, found.isEmpty() ? "The " + what + " could not be read." : found));
            }, "kestrel-" + what).start();
        }

        /** The file's name without anything that could leave the folder or end the line. */
        private static String nameOf(Context context, Uri uri, String other) {
            String name = null;
            try (Cursor row = context.getContentResolver().query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
                if (row != null && row.moveToFirst()) name = row.getString(0);
            } catch (RuntimeException ignored) { /* a name is only nice to have */ }
            if (name == null || name.isEmpty()) name = other;
            name = name.replaceAll("[/\\\\\\p{Cntrl}]", "_");
            return name.equals(".") || name.equals("..") ? other : name;
        }

        private void askForPlace() {
            Activity activity = getActivity();
            List<String> wanted = new ArrayList<>();
            try {
                PackageInfo info = activity.getPackageManager().getPackageInfo(activity.getPackageName(), PackageManager.GET_PERMISSIONS);
                if (info.requestedPermissions != null)
                    for (String permission : info.requestedPermissions)
                        if (permission.equals(Manifest.permission.ACCESS_COARSE_LOCATION)
                                || permission.equals(Manifest.permission.ACCESS_FINE_LOCATION)) wanted.add(permission);
            } catch (PackageManager.NameNotFoundException ignored) { /* this app exists */ }
            if (wanted.isEmpty()) answer(FAILED, "Package the app with a reason for using the location, in APP_LOCATION");
            else if (allowed(activity)) search(activity);
            else requestPermissions(wanted.toArray(new String[0]), REQUEST);
        }

        private static boolean allowed(Context context) {
            return context.checkSelfPermission(Manifest.permission.ACCESS_COARSE_LOCATION) == PackageManager.PERMISSION_GRANTED
                || context.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED;
        }

        @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
            if (request != REQUEST) return;
            if (agreed != null) {
                (KestrelNotices.allowed(getActivity()) ? agreed : refused).run();
                answer(CLOSED, "");
            } else if (allowed(getActivity())) search(getActivity());
            else answer(FAILED, "Location is turned off for this app in the system's settings.");
        }

        private void search(Context context) {
            LocationManager manager = (LocationManager) context.getSystemService(Context.LOCATION_SERVICE);
            if (manager == null || !manager.isLocationEnabled()) { answer(FAILED, "Location is turned off on this device."); return; }
            List<String> providers = new ArrayList<>();
            /* The first two use Wi-Fi and cell towers, which take little time and power. Where there are none, the satellites help. */
            if (manager.hasProvider(LocationManager.FUSED_PROVIDER)) providers.add(LocationManager.FUSED_PROVIDER);
            else if (manager.hasProvider(LocationManager.NETWORK_PROVIDER)) providers.add(LocationManager.NETWORK_PROVIDER);
            if (manager.hasProvider(LocationManager.GPS_PROVIDER)
                    && context.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED)
                providers.add(LocationManager.GPS_PROVIDER);
            search(context, manager, providers);
        }

        /** Asks one provider after the other. Android itself stops each search after half a minute. */
        private void search(Context context, LocationManager manager, List<String> providers) {
            if (providers.isEmpty()) { answer(FAILED, "The device could not find where it is."); return; }
            try {
                manager.getCurrentLocation(providers.remove(0), null, context.getMainExecutor(), location -> {
                    if (location == null) search(context, manager, providers);
                    else answer(GIVEN, String.format(Locale.ROOT, "%.8f %.8f %.1f",
                        location.getLatitude(), location.getLongitude(), location.getAccuracy()));
                });
            } catch (SecurityException refused) {
                /* The person took the permission back in the settings. */
                answer(FAILED, "Location is turned off for this app in the system's settings.");
            }
        }
    }
}
