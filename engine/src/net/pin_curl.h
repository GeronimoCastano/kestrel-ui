#ifndef KUI_NET_PIN_CURL_H
#define KUI_NET_PIN_CURL_H

/* A pinned certificate through libcurl, which hands out the server's certificates as PEM text. */
#include "net/pin.h"

#include <SDL3/SDL.h>
#include <curl/curl.h>
#include <stdlib.h>
#include <string.h>

/* The pin takes the place of the system's checks: pin_accepts has to follow before anything is sent. */
static inline bool pin_prepare(CURL *curl) {
    return curl_easy_setopt(curl, CURLOPT_CERTINFO, 1L) == CURLE_OK &&
           curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L) == CURLE_OK &&
           curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L) == CURLE_OK;
}

/* Whether the connection's own certificate is the pinned one. False when curl cannot tell. */
static inline bool pin_accepts(CURL *curl, const KuiPin *pin) {
    struct curl_certinfo *chain = NULL;
    if (curl_easy_getinfo(curl, CURLINFO_CERTINFO, &chain) != CURLE_OK || chain == NULL || chain->num_of_certs < 1) return false;
    const char *text = NULL;
    for (struct curl_slist *line = chain->certinfo[0]; line != NULL; line = line->next) {
        if (strncmp(line->data, "Cert:", 5) == 0) text = strstr(line->data, "-----BEGIN CERTIFICATE-----");
    }
    if (text == NULL) return false;
    text += strlen("-----BEGIN CERTIFICATE-----");
    unsigned char *der = malloc(strlen(text) / 4 * 3 + 3);
    if (der == NULL) return false;
    size_t length = 0;
    unsigned int held = 0;
    int bits = 0;
    static const char LETTERS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (; *text != '\0' && *text != '-' && *text != '='; text++) {
        const char *letter = strchr(LETTERS, *text);
        if (letter == NULL) continue;
        held = held << 6 | (unsigned int)(letter - LETTERS);
        bits += 6;
        if (bits >= 8) der[length++] = (unsigned char)(held >> (bits -= 8));
    }
    bool same = kui_pin_matches(pin, der, length);
    free(der);
    return same;
}

#endif
