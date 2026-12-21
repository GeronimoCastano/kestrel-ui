#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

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
    if (failures == 0) {
        printf("db tests passed\n");
        return 0;
    }
    return 1;
}
