/* Secure storage. A default run forces headless mode, which keeps values in memory, so it never reaches
 * the keychain or credential vault. KUI_TEST_SYSTEM_SECRETS=1 runs the same checks against the system
 * store, which writes to the user's own keychain or vault. Every item it writes is removed again. */
#include "internal.h"
#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

/* Letters, a newline, an emoji sequence joined with a zero-width joiner, all as UTF-8. */
static const char unicode[] = "\xc3\xa9\xe4\xb8\x96\xe7\x95\x8c\n\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x92\xbb";

/* Reads the value back and compares every byte, then clears the kept buffer. */
static void expect_value(const char *app, const char *name, const char *value) {
    size_t length = strlen(value);
    CHECK(kui_secret_read(app, name) == (int)length);
    bool same = true;
    for (size_t i = 0; i < length; i++) {
        if (kui_secret_byte((int)i) != (unsigned char)value[i]) same = false;
    }
    CHECK(same);
    CHECK(kui_secret_byte((int)length) == 0);
    kui_secret_clear();
}

static void expect_missing(const char *app, const char *name) {
    CHECK(kui_secret_read(app, name) == -1);
    kui_secret_clear();
}

static void test_round_trip(const char *app) {
    CHECK(kui_secret_write(app, "token", "abc"));
    expect_value(app, "token", "abc");
    CHECK(kui_secret_write(app, "token", "xy"));
    expect_value(app, "token", "xy");
    CHECK(kui_secret_write(app, "empty", ""));
    CHECK(kui_secret_read(app, "empty") == 0);
    kui_secret_clear();
    CHECK(kui_secret_write(app, "unicode", unicode));
    expect_value(app, "unicode", unicode);
    static char big[20001];
    for (size_t i = 0; i < 20000; i++) big[i] = (char)('a' + i % 26);
    big[20000] = '\0';
    CHECK(kui_secret_write(app, "big", big));
    expect_value(app, "big", big);
    CHECK(kui_secret_remove(app, "token"));
    expect_missing(app, "token");
    CHECK(kui_secret_remove(app, "token"));
    CHECK(kui_secret_remove(app, "empty"));
    CHECK(kui_secret_remove(app, "unicode"));
    CHECK(kui_secret_remove(app, "big"));
}

/* Names that differ only in case, or that look like paths, must not share a value. */
static void test_names_stay_apart(const char *app, const char *other) {
    static const char *names[] = {"a/b", "a%2fb", "..", "Token", "token", "a\\b", "a.b_c-d"};
    size_t count = sizeof(names) / sizeof(names[0]);
    for (size_t i = 0; i < count; i++) {
        char value[16];
        snprintf(value, sizeof value, "v%zu", i);
        CHECK(kui_secret_write(app, names[i], value));
    }
    for (size_t i = 0; i < count; i++) {
        char value[16];
        snprintf(value, sizeof value, "v%zu", i);
        expect_value(app, names[i], value);
    }
    CHECK(kui_secret_write(other, "a/b", "other"));
    expect_value(other, "a/b", "other");
    expect_value(app, "a/b", "v0");
    for (size_t i = 0; i < count; i++) CHECK(kui_secret_remove(app, names[i]));
    CHECK(kui_secret_remove(other, "a/b"));
}

/* Refusals never reach the store, so they are safe in every mode. */
static void test_refusals(const char *app) {
    CHECK(!kui_secret_write(app, "", "v"));
    CHECK(!kui_secret_write(app, NULL, "v"));
    CHECK(!kui_secret_write(app, "name", NULL));
    CHECK(kui_secret_read(app, "") == -2);
    CHECK(kui_secret_read(app, NULL) == -2);
    CHECK(!kui_secret_remove(app, ""));
    CHECK(!kui_secret_remove(app, NULL));
    CHECK(kui_secret_byte(-1) == 0);
    CHECK(kui_secret_byte(1000000) == 0);
    CHECK(kui_secret_byte(0) == 0);
}

static void test_encoding(void) {
    char *token = kui_secret_encode("Token");
    char *lower = kui_secret_encode("token");
    char *slash = kui_secret_encode("a/b");
    char *percent = kui_secret_encode("a%2fb");
    char *plain = kui_secret_encode("a.b_c-d");
    CHECK(token && lower && slash && percent && plain);
    if (token && lower && slash && percent && plain) {
        CHECK(strcmp(token, "%54oken") == 0);
        CHECK(strcmp(lower, "token") == 0);
        CHECK(strcmp(slash, "a%2fb") == 0);
        CHECK(strcmp(percent, "a%252fb") == 0);
        CHECK(strcmp(plain, "a.b_c-d") == 0);
    }
    free(token);
    free(lower);
    free(slash);
    free(percent);
    free(plain);
}

/* An empty identifier names the program, so the same secret is found through its file name. */
static void test_program_name(void) {
    char name[256];
    CHECK(program_name(name, sizeof name));
    CHECK(kui_secret_write("", "fallback", "kept"));
    expect_value(name, "fallback", "kept");
    expect_value(NULL, "fallback", "kept");
    CHECK(kui_secret_remove("", "fallback"));
    expect_missing(name, "fallback");
}

static void test_system_store(void) {
    char base[16];
    int length = 0;
    for (int i = 0; i < 4; i++) {
        int byte = kui_secure_random_byte();
        CHECK(byte >= 0);
        if (byte < 0) return;
        length += snprintf(base + length, sizeof base - (size_t)length, "%02x", byte);
    }
    char app_a[48], app_b[48];
    snprintf(app_a, sizeof app_a, "kui-test-%s-a", base);
    snprintf(app_b, sizeof app_b, "kui-test-%s-b", base);
    test_round_trip(app_a);
    test_names_stay_apart(app_a, app_b);
    test_refusals(app_a);
}

int main(void) {
    const char *system = getenv("KUI_TEST_SYSTEM_SECRETS");
    if (system != NULL && strcmp(system, "1") == 0) {
        SDL_unsetenv_unsafe("KUI_HEADLESS");
        test_system_store();
        if (failures == 0) printf("secret system store tests passed\n");
    } else {
        SDL_setenv_unsafe("KUI_HEADLESS", "1", 1);
        test_round_trip("kui-test-app-a");
        test_names_stay_apart("kui-test-app-a", "kui-test-app-b");
        test_refusals("kui-test-app-a");
        test_encoding();
        test_program_name();
        if (failures == 0) printf("secret tests passed\n");
    }
    return failures == 0 ? 0 : 1;
}
