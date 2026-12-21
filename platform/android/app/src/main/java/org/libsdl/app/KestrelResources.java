package org.libsdl.app;

import android.content.Context;
import android.content.res.AssetManager;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;

/** fs.resource.resolve needs filesystem paths. Ordinary UI assets stay in the APK. */
final class KestrelResources {
    static void prepare(Context context) {
        try {
            AssetManager assets = context.getAssets();
            String[] files = assets.list("kestrel-resources");
            if (files == null || files.length == 0) return;
            File root = new File(context.getCodeCacheDir(), "kestrel-resources");
            File apk = new File(context.getApplicationInfo().sourceDir);
            File marker = new File(context.getCodeCacheDir(), "kestrel-resource-version");
            String version = apk.getPath() + ":" + apk.lastModified();
            if (!root.isDirectory() || !marker.isFile() || !version.equals(new String(Files.readAllBytes(marker.toPath()), java.nio.charset.StandardCharsets.UTF_8))) {
                Files.deleteIfExists(marker.toPath());
                if (root.exists()) remove(root);
                extract(assets, "kestrel-resources", root, files);
                Files.write(marker.toPath(), version.getBytes(java.nio.charset.StandardCharsets.UTF_8));
            }
            SDLActivity.nativeSetenv("KESTREL_RESOURCE_ROOT", root.getAbsolutePath());
        } catch (IOException e) {
            throw new IllegalStateException("Cannot unpack Kestrel resources", e);
        }
    }

    private static void remove(File file) throws IOException {
        File[] children = file.listFiles();
        if (children != null) for (File child : children) remove(child);
        Files.delete(file.toPath());
    }

    private static void extract(AssetManager assets, String path, File dir, String[] files) throws IOException {
        Files.createDirectories(dir.toPath());
        for (String name : files) {
            String key = path + "/" + name;
            File file = new File(dir, name);
            String[] children = assets.list(key);
            if (children != null && children.length > 0) {
                extract(assets, key, file, children);
            } else {
                try (InputStream input = assets.open(key)) {
                    Files.copy(input, file.toPath(), StandardCopyOption.REPLACE_EXISTING);
                }
            }
        }
    }
}
