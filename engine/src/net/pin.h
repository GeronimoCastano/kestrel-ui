#ifndef KUI_NET_PIN_H
#define KUI_NET_PIN_H

#include <stdbool.h>
#include <stddef.h>

#define KUI_PIN_BYTES 32

/* What an app asks of the server's certificate. */
typedef enum {
    KUI_PIN_NONE, /* the system decides */
    KUI_PIN_SET,  /* only the certificate with this SHA-256 will do, whatever the system thinks of it */
    KUI_PIN_BAD,  /* no certificate can match, so nothing may be sent */
} KuiPinKind;

typedef struct {
    KuiPinKind kind;
    unsigned char sha256[KUI_PIN_BYTES];
} KuiPin;

/* Reads 64 hexadecimal digits, with or without colons between the bytes. NULL or "" asks for nothing. An
 * address without TLS shows no certificate, so a pin for one is bad. */
KuiPin kui_pin_read(const char *text, const char *url);
/* Whether this is the certificate, given in its DER form. */
bool kui_pin_matches(const KuiPin *pin, const void *certificate, size_t length);

#endif
