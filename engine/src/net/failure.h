#ifndef KUI_NET_FAILURE_H
#define KUI_NET_FAILURE_H

#include "kui/kui.h"

/* What a library calls a failure, as one of KUI_FAILURE_*. */
#if defined(__OBJC__)
#import <Foundation/Foundation.h>

static inline int failure_of(NSError *error) {
    if (error == nil || ![error.domain isEqualToString:NSURLErrorDomain]) return KUI_FAILURE_OTHER;
    switch (error.code) {
        case NSURLErrorNotConnectedToInternet:
        case NSURLErrorDataNotAllowed:
        case NSURLErrorInternationalRoamingOff: return KUI_FAILURE_OFFLINE;
        case NSURLErrorCannotFindHost:
        case NSURLErrorDNSLookupFailed: return KUI_FAILURE_HOST;
        case NSURLErrorCannotConnectToHost: return KUI_FAILURE_REFUSED;
        case NSURLErrorTimedOut: return KUI_FAILURE_TIMEOUT;
        case NSURLErrorSecureConnectionFailed:
        case NSURLErrorServerCertificateHasBadDate:
        case NSURLErrorServerCertificateUntrusted:
        case NSURLErrorServerCertificateHasUnknownRoot:
        case NSURLErrorServerCertificateNotYetValid: return KUI_FAILURE_CERTIFICATE;
        default: return KUI_FAILURE_OTHER;
    }
}
#elif defined(LIBCURL_VERSION_NUM)
static inline int failure_of(CURLcode code) {
    switch (code) {
        case CURLE_COULDNT_RESOLVE_HOST: return KUI_FAILURE_HOST;
        case CURLE_COULDNT_CONNECT: return KUI_FAILURE_REFUSED;
        case CURLE_OPERATION_TIMEDOUT: return KUI_FAILURE_TIMEOUT;
        case CURLE_SSL_CONNECT_ERROR:
        case CURLE_PEER_FAILED_VERIFICATION: return KUI_FAILURE_CERTIFICATE;
        default: return KUI_FAILURE_OTHER;
    }
}
#endif

#endif
