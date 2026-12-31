package org.libsdl.app;

import android.security.NetworkSecurityPolicy;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import javax.net.ssl.SSLParameters;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLSocketFactory;

/**
 * The byte stream under a live connection of the Kestrel engine (engine/src/net/socket_stream.c). An https
 * address gets TLS, with the device's certificates and a check of the server's name. One thread reads while
 * another writes, and any thread may cut the stream.
 */
public final class KestrelSocket {
    private static final int CONNECT_MS = 20000;

    private final Socket plain;
    private final Socket stream;
    private final InputStream in;
    private final OutputStream out;

    private KestrelSocket(Socket plain, Socket stream) throws IOException {
        this.plain = plain;
        this.stream = stream;
        in = stream.getInputStream();
        out = stream.getOutputStream();
    }

    /**
     * Connects to the host of an http or https address. A read that gets nothing for silentMs fails. `sha256`
     * is null, or it names the one certificate that will do. Null when the server showed another.
     */
    public static KestrelSocket open(byte[] address, int silentMs, byte[] sha256) throws IOException, GeneralSecurityException {
        URL url = new URL(new String(address, StandardCharsets.UTF_8));
        boolean secure = url.getProtocol().equals("https");
        String host = url.getHost().replace("[", "").replace("]", "");
        if (!secure && !NetworkSecurityPolicy.getInstance().isCleartextTrafficPermitted(host)) {
            throw new IOException("this app allows no plain connection to " + host);
        }
        KestrelPin pin = sha256 != null ? new KestrelPin(sha256) : null;
        Socket plain = connect(host, url.getPort() < 0 ? url.getDefaultPort() : url.getPort());
        try {
            plain.setTcpNoDelay(true);
            plain.setSoTimeout(silentMs);
            if (!secure) return new KestrelSocket(plain, plain);
            SSLSocketFactory factory = pin != null ? pin.factory() : (SSLSocketFactory) SSLSocketFactory.getDefault();
            SSLSocket tls = (SSLSocket) factory.createSocket(plain, host, plain.getPort(), true);
            /* Without this, any valid certificate would do, also one for another host. */
            if (pin == null) {
                SSLParameters parameters = tls.getSSLParameters();
                parameters.setEndpointIdentificationAlgorithm("HTTPS");
                tls.setSSLParameters(parameters);
            }
            tls.setSoTimeout(silentMs);
            tls.startHandshake();
            return new KestrelSocket(plain, tls);
        } catch (IOException | GeneralSecurityException | RuntimeException failure) {
            plain.close();
            if (pin != null && pin.sawStranger()) return null;
            throw failure;
        }
    }

    /** Tries each address of the host, since a network may carry only one of IPv6 and IPv4. */
    private static Socket connect(String host, int port) throws IOException {
        IOException last = null;
        for (InetAddress address : InetAddress.getAllByName(host)) {
            Socket socket = new Socket();
            try {
                socket.connect(new InetSocketAddress(address, port), CONNECT_MS);
                return socket;
            } catch (IOException failure) {
                socket.close();
                last = failure;
            }
        }
        throw last != null ? last : new IOException("no address for " + host);
    }

    public int read(byte[] chunk) throws IOException {
        return in.read(chunk);
    }

    public void write(byte[] data) throws IOException {
        out.write(data);
        out.flush();
    }

    /** Ends a read and a write that wait in other threads. */
    public void cut() throws IOException {
        plain.shutdownInput();
        plain.shutdownOutput();
    }

    public void close() throws IOException {
        try {
            plain.shutdownOutput();
        } catch (IOException ignored) {
            /* The other side may have closed it already. */
        }
        stream.close();
    }
}
