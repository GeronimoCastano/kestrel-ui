#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

static int b64_value(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* Forgiving base64 as in the WHATWG infra standard: ASCII whitespace is ignored,
 * one or two trailing '=' are allowed when the length is a multiple of four, and
 * any other byte outside the alphabet fails. */
static bool base64_decode(const unsigned char *in, size_t n, unsigned char **out, size_t *out_len) {
    unsigned char *clean = malloc(n > 0 ? n : 1);
    if (clean == NULL) return false;
    size_t len = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = in[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\f' || c == '\r') continue;
        clean[len++] = c;
    }
    if (len % 4 == 0 && len > 0 && clean[len - 1] == '=') {
        len--;
        if (len > 0 && clean[len - 1] == '=') len--;
    }
    if (len % 4 == 1) {
        free(clean);
        return false;
    }
    unsigned char *buf = malloc(len / 4 * 3 + 3);
    if (buf == NULL) {
        free(clean);
        return false;
    }
    size_t o = 0;
    for (size_t i = 0; i < len; i += 4) {
        size_t take = len - i < 4 ? len - i : 4;
        uint32_t group = 0;
        for (size_t k = 0; k < 4; k++) {
            int v = 0;
            if (k < take) {
                v = b64_value(clean[i + k]);
                if (v < 0) {
                    free(clean);
                    free(buf);
                    return false;
                }
            }
            group = (group << 6) | (uint32_t)v;
        }
        buf[o++] = (unsigned char)(group >> 16);
        if (take > 2) buf[o++] = (unsigned char)(group >> 8);
        if (take > 3) buf[o++] = (unsigned char)group;
    }
    free(clean);
    *out = buf;
    *out_len = o;
    return true;
}
