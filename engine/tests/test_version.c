#include "kui/kui.h"

#include <stdio.h>
#include <string.h>

int main(void) {
    if (strcmp(kui_version(), "0.1.0") != 0) {
        fprintf(stderr, "unexpected version %s\n", kui_version());
        return 1;
    }
    printf("version tests passed\n");
    return 0;
}
