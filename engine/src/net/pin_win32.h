#ifndef KUI_NET_PIN_WIN32_H
#define KUI_NET_PIN_WIN32_H

/* A pinned certificate through WinHTTP, which has no hook during the TLS handshake. Its status callback runs
 * between the handshake and the request, also for a redirect, on the thread that sends.
 *
 * WinHTTP has no way to stop a waiting call from there: it sends the request once the callback returns, also
 * after WinHttpCloseHandle. So the callback of a wrong certificate never returns. It reports the end and leaves
 * its thread, which costs the handles of that one connection. */
#include "net/pin.h"

#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>

/* Lets the handshake pass, so `callback` has to ask pin_accepts. It gets `context`. */
static inline bool pin_prepare(HINTERNET call, WINHTTP_STATUS_CALLBACK callback, void *context) {
    DWORD_PTR user = (DWORD_PTR)context;
    DWORD ignored = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_DATE_INVALID |
                    SECURITY_FLAG_IGNORE_CERT_CN_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
    return WinHttpSetStatusCallback(call, callback, WINHTTP_CALLBACK_FLAG_SEND_REQUEST, 0) != WINHTTP_INVALID_STATUS_CALLBACK &&
           WinHttpSetOption(call, WINHTTP_OPTION_CONTEXT_VALUE, &user, sizeof(user)) &&
           WinHttpSetOption(call, WINHTTP_OPTION_SECURITY_FLAGS, &ignored, sizeof(ignored));
}

static inline bool pin_accepts(HINTERNET call, const KuiPin *pin) {
    PCCERT_CONTEXT own = NULL;
    DWORD size = sizeof(own);
    if (!WinHttpQueryOption(call, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &own, &size) || own == NULL) return false;
    bool same = kui_pin_matches(pin, own->pbCertEncoded, own->cbCertEncoded);
    CertFreeCertificateContext(own);
    return same;
}

#endif
