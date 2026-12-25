/* Signs one release with Monocypher's Ed25519. release.py compiles this file and runs it.
 *
 * Standard input holds the 32 bytes of the private key and then the text to sign, so the key is
 * never on a command line, which other programs can read. The output is the public key and the
 * signature, 96 bytes. */
#include "monocypher-ed25519.h"
#include "monocypher.h"

#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

int main(void) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    uint8_t seed[32], secret[64], public_key[32], signature[64];
    if (fread(seed, 1, sizeof(seed), stdin) != sizeof(seed)) return 1;
    uint8_t *text = NULL;
    size_t length = 0, room = 0, got;
    do {
        if (length == room) {
            uint8_t *more = realloc(text, room = room ? room * 2 : 65536);
            if (more == NULL) return 1;
            text = more;
        }
        length += got = fread(text + length, 1, room - length, stdin);
    } while (got > 0);
    if (ferror(stdin)) return 1;
    crypto_ed25519_key_pair(secret, public_key, seed); /* wipes the seed */
    crypto_ed25519_sign(signature, secret, text, length);
    crypto_wipe(secret, sizeof(secret));
    free(text);
    return fwrite(public_key, 1, 32, stdout) == 32 && fwrite(signature, 1, 64, stdout) == 64 ? 0 : 1;
}
