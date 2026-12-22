package org.libsdl.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.nio.charset.StandardCharsets;
import java.security.Key;
import java.security.KeyStore;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/**
 * Secure storage for the Kestrel engine (engine/src/platform/secret_android.c). Each value is sealed with
 * AES-GCM under a key that stays in the Android Keystore. The sealed bytes go to this app's private
 * preferences. The preference key is also the additional data, so a value moved under another key does not
 * decrypt. Nothing here logs a value or puts one in an exception message.
 */
public final class KestrelSecrets {
    private static final String PREFERENCES = "kui.secrets";
    private static final String KEY_ALIAS = "kui.secrets.key";
    private static final int NONCE_BYTES = 12;
    private static final int TAG_BITS = 128;

    private KestrelSecrets() {}

    /** The value under key, or null when there is none. Throws when the store cannot open the value. */
    public static byte[] read(Context context, String key) throws Exception {
        String stored = preferences(context).getString(key, null);
        if (stored == null) return null;
        byte[] sealed = Base64.decode(stored, Base64.NO_WRAP);
        if (sealed.length < NONCE_BYTES) throw new IllegalStateException("damaged secret");
        Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.DECRYPT_MODE, key(), new GCMParameterSpec(TAG_BITS, Arrays.copyOf(sealed, NONCE_BYTES)));
        cipher.updateAAD(key.getBytes(StandardCharsets.UTF_8));
        return cipher.doFinal(sealed, NONCE_BYTES, sealed.length - NONCE_BYTES);
    }

    /** Seals value under key and stores it. The array is zeroed before this returns, so the caller's copy is not left behind. */
    public static boolean write(Context context, String key, byte[] value) throws Exception {
        try {
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.ENCRYPT_MODE, key());
            cipher.updateAAD(key.getBytes(StandardCharsets.UTF_8));
            byte[] nonce = cipher.getIV();
            byte[] body = cipher.doFinal(value);
            byte[] sealed = new byte[nonce.length + body.length];
            System.arraycopy(nonce, 0, sealed, 0, nonce.length);
            System.arraycopy(body, 0, sealed, nonce.length, body.length);
            return preferences(context).edit()
                .putString(key, Base64.encodeToString(sealed, Base64.NO_WRAP))
                .commit();
        } finally {
            Arrays.fill(value, (byte) 0);
        }
    }

    /** Removes the value under key. Succeeds when there is none. */
    public static boolean remove(Context context, String key) {
        return preferences(context).edit().remove(key).commit();
    }

    private static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
    }

    /** The Keystore key, created on first use. It is never exported, and it needs no user authentication. */
    private static SecretKey key() throws Exception {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        Key existing = store.getKey(KEY_ALIAS, null);
        if (existing instanceof SecretKey) return (SecretKey) existing;
        KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        generator.init(new KeyGenParameterSpec.Builder(KEY_ALIAS,
                KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .setKeySize(256)
            .build());
        return generator.generateKey();
    }
}
