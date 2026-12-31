package org.libsdl.app;

import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLSocketFactory;
import javax.net.ssl.TrustManager;
import javax.net.ssl.X509TrustManager;

/**
 * Trusts the one certificate that an app named by its SHA-256 (engine/src/net/pin.h), whatever the device
 * thinks of it. The TLS handshake fails for any other, so nothing is sent.
 */
final class KestrelPin implements X509TrustManager {
    private final byte[] sha256;
    private volatile boolean stranger;

    KestrelPin(byte[] sha256) {
        this.sha256 = sha256;
    }

    /** A factory of its own keeps these connections apart from those that the device trusts. */
    SSLSocketFactory factory() throws GeneralSecurityException {
        SSLContext context = SSLContext.getInstance("TLS");
        context.init(null, new TrustManager[] {this}, null);
        return context.getSocketFactory();
    }

    /** Whether a server showed another certificate. */
    boolean sawStranger() {
        return stranger;
    }

    @Override
    public void checkServerTrusted(X509Certificate[] chain, String type) throws CertificateException {
        stranger = true;
        try {
            if (chain.length > 0 && MessageDigest.isEqual(sha256, MessageDigest.getInstance("SHA-256").digest(chain[0].getEncoded()))) {
                stranger = false;
                return;
            }
        } catch (GeneralSecurityException failure) {
            throw new CertificateException(failure);
        }
        throw new CertificateException("the server has another certificate than the app expects");
    }

    @Override
    public void checkClientTrusted(X509Certificate[] chain, String type) throws CertificateException {
        throw new CertificateException("no client connects here");
    }

    @Override
    public X509Certificate[] getAcceptedIssuers() {
        return new X509Certificate[0];
    }
}
