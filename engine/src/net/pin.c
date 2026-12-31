/* One certificate that an app trusts, named by its SHA-256. The backends ask before they send anything,
 * so a server with another certificate never sees a header. */
#include "net/pin.h"

#include <SDL3/SDL.h>
#include <stdint.h>
#include <string.h>

static uint32_t turn(uint32_t word, int by) { return word >> by | word << (32 - by); }

static void sha256_block(uint32_t state[8], const unsigned char *block) {
    static const uint32_t K[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
    };
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)block[4 * i] << 24 | (uint32_t)block[4 * i + 1] << 16 | (uint32_t)block[4 * i + 2] << 8 | block[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + (turn(a, 7) ^ turn(a, 18) ^ a >> 3) + w[i - 7] + (turn(b, 17) ^ turn(b, 19) ^ b >> 10);
    }
    memcpy(v, state, sizeof(v));
    for (int i = 0; i < 64; i++) {
        uint32_t one = v[7] + (turn(v[4], 6) ^ turn(v[4], 11) ^ turn(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
        uint32_t two = (turn(v[0], 2) ^ turn(v[0], 13) ^ turn(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof(v[0]));
        v[4] += one;
        v[0] = one + two;
    }
    for (int i = 0; i < 8; i++) state[i] += v[i];
}

static void sha256(const unsigned char *data, size_t length, unsigned char out[KUI_PIN_BYTES]) {
    uint32_t state[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    size_t whole = length / 64 * 64, rest = length - whole;
    for (size_t at = 0; at < whole; at += 64) sha256_block(state, data + at);
    unsigned char tail[128] = {0};
    if (rest > 0) memcpy(tail, data + whole, rest);
    tail[rest] = 0x80;
    size_t size = rest < 56 ? 64 : 128;
    for (int i = 0; i < 8; i++) tail[size - 1 - (size_t)i] = (unsigned char)((uint64_t)length * 8 >> (8 * i));
    for (size_t at = 0; at < size; at += 64) sha256_block(state, tail + at);
    for (int i = 0; i < KUI_PIN_BYTES; i++) out[i] = (unsigned char)(state[i / 4] >> (24 - 8 * (i % 4)));
}

static int digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)SDL_tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

KuiPin kui_pin_read(const char *text, const char *url) {
    KuiPin pin = {.kind = KUI_PIN_NONE};
    if (text == NULL || text[0] == '\0') return pin;
    pin.kind = KUI_PIN_BAD;
    if (SDL_strncasecmp(url, "https://", 8) != 0 && SDL_strncasecmp(url, "wss://", 6) != 0) return pin;
    for (int i = 0; i < KUI_PIN_BYTES; i++) {
        if (i > 0 && *text == ':') text++;
        int high = digit(text[0]), low = high >= 0 ? digit(text[1]) : -1;
        if (low < 0) return pin;
        pin.sha256[i] = (unsigned char)(high << 4 | low);
        text += 2;
    }
    if (*text == '\0') pin.kind = KUI_PIN_SET;
    return pin;
}

bool kui_pin_matches(const KuiPin *pin, const void *certificate, size_t length) {
    if (pin->kind != KUI_PIN_SET || certificate == NULL || length == 0) return false;
    unsigned char seen[KUI_PIN_BYTES];
    sha256(certificate, length, seen);
    return memcmp(seen, pin->sha256, sizeof(seen)) == 0;
}
