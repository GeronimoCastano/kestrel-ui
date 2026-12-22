/* SHA-512 (FIPS 180-4) and Ed25519 signature verification (RFC 8032).
 *
 * The field arithmetic follows the layout of TweetNaCl, which is in the public domain. Only
 * verification is here: it handles public data, so nothing needs to run in constant time, and an
 * app never holds a signing key. engine/tests/test_update.c checks the RFC's vectors. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint64_t state[8];
    uint64_t length;
    unsigned char block[128];
    size_t used;
} Sha512;

static uint64_t sha512_rotate(uint64_t x, int n) { return (x >> n) | (x << (64 - n)); }

static void sha512_block(uint64_t state[8], const unsigned char *p) {
    static const uint64_t k[80] = {
        0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
        0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
        0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
        0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
        0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
        0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
        0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
        0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
        0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
        0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
        0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
        0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
        0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
        0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
        0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
        0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
        0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
        0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
        0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
        0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL,
    };
    uint64_t w[80], v[8];
    for (int i = 0; i < 16; i++) {
        w[i] = 0;
        for (int j = 0; j < 8; j++) w[i] = (w[i] << 8) | p[i * 8 + j];
    }
    for (int i = 16; i < 80; i++) {
        uint64_t a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + w[i - 7] +
               (sha512_rotate(a, 1) ^ sha512_rotate(a, 8) ^ (a >> 7)) +
               (sha512_rotate(b, 19) ^ sha512_rotate(b, 61) ^ (b >> 6));
    }
    memcpy(v, state, sizeof(v));
    for (int i = 0; i < 80; i++) {
        uint64_t t1 = v[7] + (sha512_rotate(v[4], 14) ^ sha512_rotate(v[4], 18) ^ sha512_rotate(v[4], 41)) +
                      ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
        uint64_t t2 = (sha512_rotate(v[0], 28) ^ sha512_rotate(v[0], 34) ^ sha512_rotate(v[0], 39)) +
                      ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof(v[0]));
        v[4] += t1;
        v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) state[i] += v[i];
}

static void sha512_init(Sha512 *s) {
    static const uint64_t start[8] = {
        0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL, 0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL,
    };
    memcpy(s->state, start, sizeof(start));
    s->length = 0;
    s->used = 0;
}

static void sha512_add(Sha512 *s, const unsigned char *data, size_t length) {
    s->length += length;
    while (length > 0) {
        size_t take = sizeof(s->block) - s->used;
        if (take > length) take = length;
        memcpy(s->block + s->used, data, take);
        s->used += take;
        data += take;
        length -= take;
        if (s->used == sizeof(s->block)) {
            sha512_block(s->state, s->block);
            s->used = 0;
        }
    }
}

static void sha512_finish(Sha512 *s, unsigned char out[64]) {
    uint64_t bits = s->length * 8;
    s->block[s->used++] = 0x80;
    if (s->used > 112) {
        memset(s->block + s->used, 0, sizeof(s->block) - s->used);
        sha512_block(s->state, s->block);
        s->used = 0;
    }
    memset(s->block + s->used, 0, sizeof(s->block) - s->used);
    for (int i = 0; i < 8; i++) s->block[127 - i] = (unsigned char)(bits >> (8 * i));
    sha512_block(s->state, s->block);
    for (int i = 0; i < 64; i++) out[i] = (unsigned char)(s->state[i / 8] >> (56 - 8 * (i % 8)));
}

/* A field element modulo 2^255 - 19 in sixteen 16-bit limbs. */
typedef int64_t Fe[16];

static const Fe FE_ONE = {1};
static const Fe FE_D = {0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
                        0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203};
static const Fe FE_2D = {0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0,
                         0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406};
static const Fe FE_ROOT = {0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
                           0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83};
static const Fe FE_BASE_X = {0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c,
                             0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169};
static const Fe FE_BASE_Y = {0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
                             0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666};

static void fe_copy(Fe o, const Fe a) { memcpy(o, a, sizeof(Fe)); }

static void fe_carry(Fe o) {
    for (int i = 0; i < 16; i++) {
        o[i] += 65536;
        int64_t c = o[i] >> 16;
        o[i] -= c * 65536;
        if (i < 15) o[i + 1] += c - 1;
        else o[0] += 38 * (c - 1);
    }
}

static void fe_add(Fe o, const Fe a, const Fe b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void fe_sub(Fe o, const Fe a, const Fe b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }

static void fe_mul(Fe o, const Fe a, const Fe b) {
    int64_t t[31] = {0};
    for (int i = 0; i < 16; i++) {
        for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
    }
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    memcpy(o, t, sizeof(Fe));
    fe_carry(o);
    fe_carry(o);
}

/* a^(2^top - ones), the shape of both exponents below: every bit set but the listed ones. */
static void fe_power(Fe o, const Fe a, int top, int skip1, int skip2) {
    Fe c;
    fe_copy(c, a);
    for (int bit = top; bit >= 0; bit--) {
        fe_mul(c, c, c);
        if (bit != skip1 && bit != skip2) fe_mul(c, c, a);
    }
    fe_copy(o, c);
}

static void fe_pack(unsigned char out[32], const Fe a) {
    Fe t, m;
    fe_copy(t, a);
    fe_carry(t);
    fe_carry(t);
    fe_carry(t);
    for (int pass = 0; pass < 2; pass++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        bool below = ((m[15] >> 16) & 1) != 0;
        m[14] &= 0xffff;
        if (!below) fe_copy(t, m);
    }
    for (int i = 0; i < 16; i++) {
        out[2 * i] = (unsigned char)(t[i] & 0xff);
        out[2 * i + 1] = (unsigned char)((t[i] >> 8) & 0xff);
    }
}

static bool fe_equal(const Fe a, const Fe b) {
    unsigned char x[32], y[32];
    fe_pack(x, a);
    fe_pack(y, b);
    return memcmp(x, y, 32) == 0;
}

static bool fe_odd(const Fe a) {
    unsigned char d[32];
    fe_pack(d, a);
    return (d[0] & 1) != 0;
}

/* A point in extended coordinates: X, Y, Z, T. */
typedef Fe Point25519[4];

static void point_add(Point25519 p, Point25519 q) {
    Fe a, b, c, d, t, e, f, g, h;
    fe_sub(a, p[1], p[0]);
    fe_sub(t, q[1], q[0]);
    fe_mul(a, a, t);
    fe_add(b, p[0], p[1]);
    fe_add(t, q[0], q[1]);
    fe_mul(b, b, t);
    fe_mul(c, p[3], q[3]);
    fe_mul(c, c, FE_2D);
    fe_mul(d, p[2], q[2]);
    fe_add(d, d, d);
    fe_sub(e, b, a);
    fe_sub(f, d, c);
    fe_add(g, d, c);
    fe_add(h, b, a);
    fe_mul(p[0], e, f);
    fe_mul(p[1], h, g);
    fe_mul(p[2], g, f);
    fe_mul(p[3], e, h);
}

static void point_multiply(Point25519 out, Point25519 q, const unsigned char s[32]) {
    memset(out, 0, sizeof(Point25519));
    out[1][0] = 1;
    out[2][0] = 1;
    for (int i = 255; i >= 0; i--) {
        Point25519 twice;
        memcpy(twice, out, sizeof(twice));
        point_add(out, twice);
        if ((s[i / 8] >> (i & 7)) & 1) point_add(out, q);
    }
}

/* The negated public key, or false when the bytes are not a point on the curve. */
static bool point_unpack_negative(Point25519 r, const unsigned char key[32]) {
    Fe t, check, num, den, den2, den4, den6;
    for (int i = 0; i < 16; i++) r[1][i] = key[2 * i] + ((int64_t)key[2 * i + 1] << 8);
    r[1][15] &= 0x7fff;
    fe_copy(r[2], FE_ONE);
    fe_mul(num, r[1], r[1]);
    fe_mul(den, num, FE_D);
    fe_sub(num, num, r[2]);
    fe_add(den, r[2], den);
    fe_mul(den2, den, den);
    fe_mul(den4, den2, den2);
    fe_mul(den6, den4, den2);
    fe_mul(t, den6, num);
    fe_mul(t, t, den);
    fe_power(t, t, 250, 1, -1); /* (p - 5) / 8 = 2^252 - 3 */
    fe_mul(t, t, num);
    fe_mul(t, t, den);
    fe_mul(t, t, den);
    fe_mul(r[0], t, den);
    fe_mul(check, r[0], r[0]);
    fe_mul(check, check, den);
    if (!fe_equal(check, num)) fe_mul(r[0], r[0], FE_ROOT);
    fe_mul(check, r[0], r[0]);
    fe_mul(check, check, den);
    if (!fe_equal(check, num)) return false;
    if (fe_odd(r[0]) == ((key[31] >> 7) != 0)) {
        Fe zero = {0};
        fe_sub(r[0], zero, r[0]);
    }
    fe_mul(r[3], r[0], r[1]);
    return true;
}

static const unsigned char ORDER_25519[32] = {
    0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10};

static bool scalar_below_order(const unsigned char s[32]) {
    for (int i = 31; i >= 0; i--) {
        if (s[i] != ORDER_25519[i]) return s[i] < ORDER_25519[i];
    }
    return false;
}

/* A 512-bit little-endian number modulo the group order, one bit at a time: 512 cheap steps. */
static void scalar_reduce(unsigned char out[32], const unsigned char in[64]) {
    unsigned char r[32] = {0};
    for (int bit = 511; bit >= 0; bit--) {
        int carry = (in[bit / 8] >> (bit & 7)) & 1;
        for (int i = 0; i < 32; i++) {
            int value = (r[i] << 1) | carry;
            r[i] = (unsigned char)value;
            carry = value >> 8;
        }
        if (!scalar_below_order(r)) {
            int borrow = 0;
            for (int i = 0; i < 32; i++) {
                int value = r[i] - ORDER_25519[i] - borrow;
                r[i] = (unsigned char)value;
                borrow = value < 0;
            }
        }
    }
    memcpy(out, r, 32);
}

static bool ed25519_verify(const unsigned char signature[64], const unsigned char key[32],
                           const unsigned char *message, size_t length) {
    Point25519 a, ka, sb, base;
    if (!scalar_below_order(signature + 32) || !point_unpack_negative(a, key)) return false;
    unsigned char digest[64], k[32], packed[32];
    Sha512 hash;
    sha512_init(&hash);
    sha512_add(&hash, signature, 32);
    sha512_add(&hash, key, 32);
    sha512_add(&hash, message, length);
    sha512_finish(&hash, digest);
    scalar_reduce(k, digest);
    point_multiply(ka, a, k);
    fe_copy(base[0], FE_BASE_X);
    fe_copy(base[1], FE_BASE_Y);
    fe_copy(base[2], FE_ONE);
    fe_mul(base[3], FE_BASE_X, FE_BASE_Y);
    point_multiply(sb, base, signature + 32);
    point_add(ka, sb);
    /* The result must encode to the signature's first half. */
    Fe inverse, x, y;
    fe_power(inverse, ka[2], 253, 2, 4); /* p - 2 */
    fe_mul(x, ka[0], inverse);
    fe_mul(y, ka[1], inverse);
    fe_pack(packed, y);
    if (fe_odd(x)) packed[31] ^= 0x80;
    return memcmp(packed, signature, 32) == 0;
}
