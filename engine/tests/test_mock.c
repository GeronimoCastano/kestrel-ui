#include "kui/kui.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

int main(void) {
    char first[512];
    char second[512];
    int length = kui_mock_stream("run the shell test", first, sizeof(first));
    CHECK(length > 0);
    CHECK(kui_mock_stream("run the shell test", second, sizeof(second)) == length);
    CHECK(strcmp(first, second) == 0);
    CHECK(strstr(first, "I will inspect the tree first.") != NULL);
    CHECK(kui_mock_token_count(first) > 10);
    CHECK(kui_mock_token_count("") == 0);
    if (failures == 0) {
        printf("mock tests passed\n");
        return 0;
    }
    return 1;
}
