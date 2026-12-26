#include "kui/kui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

/* Reads the SQLite message of the last failed call, cut to fit the buffer. */
static void read_error(int64_t db, char *out, size_t size) {
    size_t length = (size_t)kui_db_error_len(db);
    size_t count = length < size - 1 ? length : size - 1;
    for (size_t i = 0; i < count; i++) out[i] = (char)kui_db_error_byte(db, (int)i);
    out[count] = '\0';
}

static int64_t row_count(int64_t db, const char *table) {
    char sql[128];
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM %s", table);
    return kui_db_query(db, sql) == 1 ? kui_db_query_int(db, 0, 0) : -1;
}

static void bind_text(int64_t db, const char *text) { kui_db_bind_text(db, text, (double)strlen(text)); }

/* Bound values are data, never SQL text, and a failed call runs nothing. */
static void bound_value_tests(void) {
    char message[256];
    int64_t db = kui_db_open(":memory:");
    CHECK(db > 0);
    CHECK(kui_db_exec(db, "CREATE TABLE t(v TEXT)") == 0);

    const char *injection = "'); DROP TABLE t;--";
    bind_text(db, injection);
    CHECK(kui_db_exec(db, "INSERT INTO t(v) VALUES (?)") == 0);
    CHECK(kui_db_query(db, "SELECT v FROM t") == 1);
    CHECK(strcmp(kui_db_query_text(db, 0, 0), injection) == 0);
    CHECK(row_count(db, "t") == 1);

    /* é, 世界, a newline and a joined emoji: UTF-8 bytes come back unchanged. */
    const char *unicode_text = "\xc3\xa9\xe4\xb8\x96\xe7\x95\x8c\n\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x92\xbb";
    bind_text(db, unicode_text);
    CHECK(kui_db_query(db, "SELECT ? AS v") == 1);
    CHECK(strcmp(kui_db_query_text(db, 0, 0), unicode_text) == 0);
    CHECK(kui_db_query_text_len(db, 0, 0) == (int)strlen(unicode_text));

    /* An empty string binds as text; NULL stays NULL. */
    bind_text(db, "");
    CHECK(kui_db_query(db, "SELECT typeof(?)") == 1);
    CHECK(strcmp(kui_db_query_text(db, 0, 0), "text") == 0);
    kui_db_bind_null(db);
    CHECK(kui_db_query(db, "SELECT typeof(?)") == 1);
    CHECK(strcmp(kui_db_query_text(db, 0, 0), "null") == 0);

    kui_db_bind_real(db, 1.5);
    CHECK(kui_db_query(db, "SELECT typeof(?)") == 1);
    CHECK(strcmp(kui_db_query_text(db, 0, 0), "real") == 0);
    kui_db_bind_real(db, NAN);
    CHECK(kui_db_query(db, "SELECT ?") == -1);
    read_error(db, message, sizeof(message));
    CHECK(strcmp(message, "NaN cannot be bound as a real") == 0);

    /* 2^53 - 1 is exact; 2^53 is refused, since a neighbouring integer would round to it. */
    kui_db_bind_int(db, 9007199254740991.0);
    CHECK(kui_db_query(db, "SELECT ?") == 1);
    CHECK(kui_db_query_int(db, 0, 0) == 9007199254740991LL);
    kui_db_bind_int(db, -9007199254740991.0);
    CHECK(kui_db_query(db, "SELECT ?") == 1);
    CHECK(kui_db_query_int(db, 0, 0) == -9007199254740991LL);
    kui_db_bind_int(db, 9007199254740992.0);
    CHECK(kui_db_query(db, "SELECT ?") == -1);
    read_error(db, message, sizeof(message));
    CHECK(strcmp(message, "integer outside -9007199254740991 to 9007199254740991") == 0);

    kui_db_bind_text(db, NULL, 0);
    CHECK(kui_db_exec(db, "INSERT INTO t(v) VALUES (?)") == -1);
    read_error(db, message, sizeof(message));
    CHECK(strcmp(message, "no text to bind") == 0);
    kui_db_bind_text(db, "a\0b", 3);
    CHECK(kui_db_exec(db, "INSERT INTO t(v) VALUES (?)") == -1);
    read_error(db, message, sizeof(message));
    CHECK(strcmp(message, "text with a zero byte cannot be bound") == 0);
    CHECK(row_count(db, "t") == 1);

    /* A wrong count fails before SQLite runs anything. */
    CHECK(kui_db_exec(db, "CREATE TABLE u(a, b)") == 0);
    bind_text(db, "one");
    CHECK(kui_db_exec(db, "INSERT INTO u VALUES (?, ?)") == -1);
    read_error(db, message, sizeof(message));
    CHECK(strcmp(message, "statement has 2 parameters but 1 values were given") == 0);
    CHECK(row_count(db, "u") == 0);
    bind_text(db, "one");
    bind_text(db, "two");
    bind_text(db, "three");
    CHECK(kui_db_exec(db, "INSERT INTO u VALUES (?, ?)") == -1);
    read_error(db, message, sizeof(message));
    CHECK(strcmp(message, "statement has 2 parameters but 3 values were given") == 0);
    CHECK(row_count(db, "u") == 0);

    /* Two statements cannot share one set of values, so neither runs. */
    bind_text(db, "a");
    bind_text(db, "b");
    CHECK(kui_db_exec(db, "INSERT INTO u VALUES (?, 1); INSERT INTO u VALUES (?, 2)") == -1);
    read_error(db, message, sizeof(message));
    CHECK(strcmp(message, "values need exactly one SQL statement") == 0);
    CHECK(row_count(db, "u") == 0);

    /* Every failed call above consumed its values, so this plain statement binds nothing. */
    CHECK(kui_db_exec(db, "INSERT INTO u VALUES ('plain', 3)") == 0);
    CHECK(kui_db_error_len(db) == 0);
    CHECK(row_count(db, "u") == 1);

    bind_text(db, "bound");
    CHECK(kui_db_exec(db, "INSERT INTO u VALUES (?, 4)") == 0);
    CHECK(row_count(db, "u") == 2);

    bind_text(db, "plain");
    CHECK(kui_db_query(db, "SELECT a, b FROM u WHERE a = ?") == 1);
    CHECK(kui_db_query_columns(db) == 2);
    CHECK(strcmp(kui_db_query_text(db, 0, 0), "plain") == 0);
    CHECK(kui_db_query_int(db, 0, 1) == 3);
    bind_text(db, "absent");
    CHECK(kui_db_query(db, "SELECT a FROM u WHERE a = ?") == 0);

    CHECK(kui_db_query(db, "SELECT nope FROM u") == -1);
    read_error(db, message, sizeof(message));
    CHECK(strcmp(message, "no such column: nope") == 0);
    CHECK(kui_db_query(db, "SELECT 1") == 1);
    CHECK(kui_db_error_len(db) == 0);

    /* Parameters and text grow with the data, so there is no fixed cap. */
    enum { PARAMETERS = 1000 };
    char wide[PARAMETERS * 2 + 16];
    strcpy(wide, "SELECT ?");
    kui_db_bind_int(db, 0.0);
    for (int i = 1; i < PARAMETERS; i++) {
        strcat(wide, ",?");
        kui_db_bind_int(db, (double)i);
    }
    CHECK(kui_db_query(db, wide) == 1);
    CHECK(kui_db_query_columns(db) == PARAMETERS);
    CHECK(kui_db_query_int(db, 0, PARAMETERS - 1) == PARAMETERS - 1);

    size_t size = (size_t)1 << 20;
    char *big = malloc(size + 1);
    CHECK(big != NULL);
    if (big != NULL) {
        memset(big, 'a', size);
        big[size] = '\0';
        bind_text(db, big);
        CHECK(kui_db_query(db, "SELECT length(?)") == 1);
        CHECK(kui_db_query_int(db, 0, 0) == (int64_t)size);
        free(big);
    }

    /* An invalid handle ignores the bind, and the exec fails without running anything. */
    bind_text(0, "ignored");
    CHECK(kui_db_exec(0, "SELECT 1") == -1);

    /* Closing a connection drops its unused values, so the next connection starts clean. */
    bind_text(db, "left behind");
    kui_db_close(db);
    db = kui_db_open(":memory:");
    CHECK(db > 0);
    CHECK(kui_db_exec(db, "CREATE TABLE w(v)") == 0);
    CHECK(kui_db_error_len(db) == 0);
    kui_db_close(db);
}

int main(void) {
    char path[256];
    snprintf(path, sizeof(path), "/tmp/kui-db-%d.sqlite", (int)getpid());
    remove(path);
    int64_t db = kui_db_open(path);
    CHECK(db > 0);
    CHECK(kui_db_exec(db, "CREATE TABLE kv(key TEXT PRIMARY KEY, value TEXT)") == 0);
    CHECK(kui_db_put_int(db, "route", 42) == 0);
    CHECK(kui_db_put_text(db, "draft", "unsent") == 0);
    CHECK(kui_db_get_int(db, "route", -1) == 42);
    CHECK(kui_db_get_int(db, "missing", 7) == 7);
    CHECK(kui_db_get_text_len(db, "draft") == 6);
    CHECK(kui_db_get_text_byte(db, "draft", 0) == 'u');
    const char *unicode = "é世界\n👩‍💻";
    CHECK(kui_db_put_text(db, "unicode", unicode) == 0);
    CHECK(kui_db_query(db, "SELECT key, value FROM kv ORDER BY key") == 3);
    CHECK(kui_db_query_columns(db) == 2);
    CHECK(strcmp(kui_db_query_text(db, 0, 0), "draft") == 0);
    CHECK(strcmp(kui_db_query_text(db, 1, 0), "route") == 0);
    CHECK(strcmp(kui_db_query_text(db, 2, 0), "unicode") == 0);
    CHECK(strcmp(kui_db_query_text(db, 3, 0), "") == 0);
    CHECK(kui_db_query(db, "SELECT no_such_column FROM kv") == -1);
    CHECK(kui_db_query(db, "SELECT 202612080930, -9000000000, 42") == 1);
    CHECK(kui_db_query_int(db, 0, 0) == 202612080930LL);
    CHECK(kui_db_query_int(db, 0, 1) == -9000000000LL);
    CHECK(kui_db_query_int(db, 0, 2) == 42);
    CHECK(kui_db_query_int(db, 1, 0) == 0);
    CHECK(kui_db_read_text(db, "unicode") == (int)strlen(unicode));
    for (int i = 0; i < (int)strlen(unicode); i++) CHECK(kui_db_read_byte(db, i) == (unsigned char)unicode[i]);
    CHECK(kui_db_put_text(db, "unicode", "changed") == 0);
    CHECK(kui_db_read_byte(db, 0) == 0xC3); /* An explicit read snapshot survives writes. */
    CHECK(kui_db_read_byte(db, -1) == 0 && kui_db_read_byte(db, 999) == 0);
    CHECK(kui_db_read_text(db, "missing") == -1 && kui_db_read_byte(db, 0) == 0);
    CHECK(kui_db_put_text(db, "empty", "") == 0 && kui_db_read_text(db, "empty") == 0);
    kui_db_close(db);
    CHECK(kui_db_read_byte(db, 0) == 0 && kui_db_read_text(db, "draft") == -1);

    db = kui_db_open(path);
    CHECK(db > 0);
    CHECK(kui_db_get_int(db, "route", -1) == 42);
    CHECK(kui_db_get_text_len(db, "draft") == 6);
    kui_db_close(db);

    pid_t child = fork();
    if (child == 0) {
        int64_t crashed = kui_db_open(path);
        kui_db_put_int(crashed, "crash.route", 77);
        _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    db = kui_db_open(path);
    CHECK(db > 0);
    CHECK(kui_db_get_int(db, "crash.route", -1) == 77);
    kui_db_close(db);
    remove(path);
    setenv("KUI_HEADLESS", "1", 1);
    unsetenv("KUI_TEST_DB_OVERRIDE");
    db = kui_db_open_app("tests", "KUI_TEST_DB_OVERRIDE");
    CHECK(db > 0 && kui_db_exec(db, "CREATE TABLE ephemeral(value)") == 0);
    kui_db_close(db);
    db = kui_db_open_app("tests", "KUI_TEST_DB_OVERRIDE");
    CHECK(db > 0 && kui_db_exec(db, "SELECT * FROM ephemeral") == -1);
    kui_db_close(db);
    /* A test keeps its files in its own folder, and finds them again when the app opens a second time. */
    setenv("KESTREL_TEST_FOLDER", "/tmp/kui-test-folder", 1);
    db = kui_db_open_app("tests", "KUI_TEST_DB_OVERRIDE");
    CHECK(db > 0 && kui_db_exec(db, "CREATE TABLE IF NOT EXISTS kept(value)") == 0);
    kui_db_close(db);
    CHECK(access("/tmp/kui-test-folder/tests/state.sqlite3", F_OK) == 0);
    db = kui_db_open_app("tests", "KUI_TEST_DB_OVERRIDE");
    CHECK(db > 0 && kui_db_exec(db, "SELECT * FROM kept") == 0);
    kui_db_close(db);
    remove("/tmp/kui-test-folder/tests/state.sqlite3");
    unsetenv("KESTREL_TEST_FOLDER");
    setenv("KUI_TEST_DB_OVERRIDE", path, 1);
    db = kui_db_open_app("tests", "KUI_TEST_DB_OVERRIDE");
    CHECK(db > 0 && access(path, F_OK) == 0);
    kui_db_close(db);
    /* Preferences share one connection and survive a restart. */
    remove(path);
    setenv("KUI_PREFERENCES_DB", path, 1);
    db = kui_db_preferences();
    CHECK(db > 0 && kui_db_preferences() == db);
    CHECK(kui_db_put_text(db, "layout", "\"es\"") == 0);
    kui_db_close(db);
    db = kui_db_preferences();
    CHECK(db > 0 && kui_db_read_text(db, "layout") == 4);
    kui_db_close(db);
    remove(path);
    bound_value_tests();
    if (failures == 0) {
        printf("db tests passed\n");
        return 0;
    }
    return 1;
}
