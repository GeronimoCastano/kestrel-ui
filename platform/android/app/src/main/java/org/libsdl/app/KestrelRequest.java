package org.libsdl.app;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;

/**
 * One HTTP request for the Kestrel engine (engine/src/net/http.c), sent by the system's own client, so the
 * device's certificates, proxy and cleartext rules apply. The engine calls it on a thread of its own. Text
 * travels as UTF-8 bytes. A failure is an exception, which the engine turns into status 0.
 */
public final class KestrelRequest {
    /** Sixty seconds without data, as on the other platforms. A large download may take longer. */
    private static final int SILENT_MS = 60000;

    private final HttpURLConnection connection;
    private final InputStream body;
    private final int status;

    private KestrelRequest(HttpURLConnection connection) throws IOException {
        this.connection = connection;
        status = connection.getResponseCode();
        body = status >= 400 ? connection.getErrorStream() : connection.getInputStream();
    }

    /** Sends the request and waits for the response's headers. Headers are "Name: value" lines. */
    public static KestrelRequest open(byte[] method, byte[] url, byte[] headers, byte[] body) throws IOException {
        /* The cast refuses file:, jar: and the like. */
        HttpURLConnection connection = (HttpURLConnection) new URL(text(url)).openConnection();
        try {
            String verb = text(method);
            connection.setConnectTimeout(SILENT_MS);
            connection.setReadTimeout(SILENT_MS);
            connection.setRequestMethod(verb);
            for (String line : text(headers).split("\n")) {
                int colon = line.indexOf(':');
                if (colon > 0) connection.addRequestProperty(line.substring(0, colon).trim(), line.substring(colon + 1).trim());
            }
            if (body == null && (verb.equals("POST") || verb.equals("PUT"))) body = new byte[0];
            if (body != null) {
                /* The system would send a GET that has a body as a POST. */
                if (verb.equals("GET") || verb.equals("HEAD")) throw new IOException("a " + verb + " request has no body");
                connection.setDoOutput(true);
                try (OutputStream out = connection.getOutputStream()) {
                    out.write(body);
                }
            }
            return new KestrelRequest(connection);
        } catch (IOException | RuntimeException failure) {
            connection.disconnect();
            throw failure;
        }
    }

    public int status() {
        return status;
    }

    /** The response's headers as "Name: value" lines. */
    public byte[] headers() throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        for (int i = 0; ; i++) {
            String value = connection.getHeaderField(i);
            if (value == null) return out.toByteArray();
            String name = connection.getHeaderFieldKey(i);
            /* The status line has no name, and the system adds times of its own. */
            if (name != null && !name.startsWith("X-Android-")) out.write((name + ": " + value + "\n").getBytes(StandardCharsets.UTF_8));
        }
    }

    /** Reads the next bytes of the body. Returns -1 at its end. */
    public int read(byte[] chunk) throws IOException {
        return body == null ? -1 : body.read(chunk);
    }

    /** `whole` keeps the connection for the next request to the same server. */
    public void close(boolean whole) throws IOException {
        if (!whole) connection.disconnect();
        else if (body != null) body.close();
    }

    private static String text(byte[] bytes) {
        return new String(bytes, StandardCharsets.UTF_8);
    }
}
