/* Release signatures against RFC 8032's vectors, and the parts of an update that need no package. */
#include "kui/kui.h"
#include "monocypher/monocypher-ed25519.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static size_t from_hex(const char *text, unsigned char *out) {
    size_t length = strlen(text) / 2;
    for (size_t i = 0; i < length; i++) {
        unsigned value = 0;
        sscanf(text + 2 * i, "%2x", &value);
        out[i] = (unsigned char)value;
    }
    return length;
}

static bool verify(const char *key, const char *message, const char *signature) {
    unsigned char k[32], m[8], s[64];
    from_hex(key, k);
    from_hex(signature, s);
    size_t length = from_hex(message, m);
    return crypto_ed25519_check(s, k, m, length) == 0;
}

static void test_signatures(void) {
    /* RFC 8032, section 7.1, tests 1 to 3. */
    static const char *vectors[][3] = {
        {"d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
         "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
         "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
        {"3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
         "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
         "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"},
        {"fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025", "af82",
         "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac"
         "18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"},
    };
    for (int i = 0; i < 3; i++) {
        CHECK(verify(vectors[i][0], vectors[i][1], vectors[i][2]));
        CHECK(!verify(vectors[i][0], "00", vectors[i][2]));
        CHECK(!verify(vectors[(i + 1) % 3][0], vectors[i][1], vectors[i][2]));
    }
    /* The same signature with the group order added to its second half: valid arithmetic, but a
     * second spelling of one signature, which the RFC refuses. */
    unsigned char s[64], k[32], m[1] = {0x72};
    from_hex(vectors[1][2], s);
    from_hex(vectors[1][0], k);
    static const unsigned char order[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
                                            0xa2, 0xde, 0xf9, 0xde, 0x14, [31] = 0x10};
    int carry = 0;
    for (int i = 0; i < 32; i++) {
        int sum = s[32 + i] + order[i] + carry;
        s[32 + i] = (unsigned char)sum;
        carry = sum >> 8;
    }
    CHECK(crypto_ed25519_check(s, k, m, 1) != 0);
}

static void test_text(void) {
    const char *key = "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c";
    const char *signature = "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
                            "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00";
    CHECK(kui_update_verify("r", signature, key));
    CHECK(!kui_update_verify("R", signature, key));
    CHECK(!kui_update_verify("r", signature + 1, key));
    CHECK(!kui_update_verify("r", "", key));
    CHECK(!kui_update_verify("r", signature, ""));
    CHECK(!kui_update_verify("r", signature, "zz4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c"));
}

int main(void) {
    test_signatures();
    test_text();
    /* A development build has no package: nothing replaces it. */
    CHECK(kui_update_kind() == KUI_UPDATE_NONE || kui_update_kind() == KUI_UPDATE_MANUAL);
    CHECK(kui_package_dir_byte(0) > 0 && kui_package_dir_byte(1 << 20) == -1);
    CHECK(!kui_update_prepare(0, "/nowhere", "00", 1));
    CHECK(!kui_update_install(false));
    if (failures == 0) printf("update tests passed\n");
    return failures == 0 ? 0 : 1;
}
