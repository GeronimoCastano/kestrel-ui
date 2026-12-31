#ifndef KUI_NET_PIN_APPLE_H
#define KUI_NET_PIN_APPLE_H

/* A pinned certificate through NSURLSession, which asks its delegate during the TLS handshake. */
#import <Foundation/Foundation.h>
#import <Security/Security.h>

#include "net/pin.h"

/* An app links the engine's archive directly, so the object names the framework itself. */
__asm__(".linker_option \"-framework\", \"Security\"");

/* Answers a challenge of a session with a pin. False when the server showed another certificate. */
static inline bool pin_answer(const KuiPin *pin, NSURLAuthenticationChallenge *challenge,
                              void (^answer)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
    if (![challenge.protectionSpace.authenticationMethod isEqualToString:NSURLAuthenticationMethodServerTrust]) {
        answer(NSURLSessionAuthChallengePerformDefaultHandling, nil);
        return true;
    }
    SecTrustRef trust = challenge.protectionSpace.serverTrust;
    NSArray *chain = trust != NULL ? CFBridgingRelease(SecTrustCopyCertificateChain(trust)) : nil;
    NSData *own = chain.count > 0 ? CFBridgingRelease(SecCertificateCopyData((__bridge SecCertificateRef)chain[0])) : nil;
    bool same = kui_pin_matches(pin, own.bytes, own.length);
    if (same) answer(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:trust]);
    else answer(NSURLSessionAuthChallengeCancelAuthenticationChallenge, nil);
    return same;
}

#endif
