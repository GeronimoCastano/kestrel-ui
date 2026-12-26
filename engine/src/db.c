#include "internal.h"

#include <sqlite3.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#define KUI_DB_MAX 16

static sqlite3 *g_dbs[KUI_DB_MAX];
static unsigned char *g_text[KUI_DB_MAX];
static int g_text_len[KUI_DB_MAX];
static char **g_query[KUI_DB_MAX];
static int g_query_rows[KUI_DB_MAX];
static int g_query_columns[KUI_DB_MAX];
/* A table built from bound values is freed cell by cell; sqlite3_get_table's is not ours to free. */
static bool g_query_owned[KUI_DB_MAX];

/* A value from kui_db_bind_*. Text is a copy, so an empty string is non-NULL and binds as text. */
typedef enum { KUI_DB_TEXT, KUI_DB_INT, KUI_DB_REAL, KUI_DB_NULL } KuiDbKind;
typedef struct {
    KuiDbKind kind;
    char *text;
    size_t length;
    double number;
} KuiDbValue;
typedef struct {
    KuiDbValue *values;
    size_t count;
    size_t capacity;
    /* The first bind that could not store its value. A static message, so it needs no free. */
    const char *error;
} KuiDbPending;
static KuiDbPending g_pending[KUI_DB_MAX];
/* The SQLite message of the last failed exec or query on each connection. */
static char *g_error[KUI_DB_MAX];

static sqlite3 *db_from(KuiDb handle) {
    int index = (int)handle - 1;
    if (index < 0 || index >= KUI_DB_MAX) {
        return NULL;
    }
    return g_dbs[index];
}

static void free_cells(char **cells, size_t count) {
    for (size_t i = 0; i < count; i++) free(cells[i]);
    free(cells);
}

static void free_query(int slot) {
    if (g_query[slot] != NULL) {
        if (g_query_owned[slot]) {
            free_cells(g_query[slot], (size_t)(g_query_rows[slot] + 1) * (size_t)g_query_columns[slot]);
        } else {
            sqlite3_free_table(g_query[slot]);
        }
    }
    g_query[slot] = NULL;
    g_query_rows[slot] = 0;
    g_query_columns[slot] = 0;
    g_query_owned[slot] = false;
}

/* Replaces the message of the last failed call. NULL clears it after a success. */
static void set_db_error(int slot, const char *message) {
    free(g_error[slot]);
    g_error[slot] = NULL;
    if (message == NULL) return;
    size_t length = strlen(message);
    g_error[slot] = malloc(length + 1);
    if (g_error[slot] != NULL) memcpy(g_error[slot], message, length + 1);
}

static void free_pending(KuiDbPending *pending) {
    for (size_t i = 0; i < pending->count; i++) free(pending->values[i].text);
    free(pending->values);
    memset(pending, 0, sizeof(*pending));
}

/* The call that consumes the pending values owns them, so they are freed on every path. */
static KuiDbPending take_pending(int slot) {
    KuiDbPending pending = g_pending[slot];
    memset(&g_pending[slot], 0, sizeof(g_pending[slot]));
    return pending;
}

KuiDb kui_db_open(const char *path) {
    if (path == NULL) {
        return 0;
    }
    for (int i = 0; i < KUI_DB_MAX; i++) {
        if (g_dbs[i] == NULL) {
            sqlite3 *db = NULL;
            if (sqlite3_open(path, &db) != SQLITE_OK) {
                if (db != NULL) {
                    sqlite3_close(db);
                }
                return 0;
            }
#if !defined(_WIN32)
            /* Profiles hold drafts, history and optional backend credentials: keep them owner-only. */
            if (path[0] != '\0') chmod(path, S_IRUSR | S_IWUSR);
#endif
            sqlite3_busy_timeout(db, 250);
            /* Clear deleted draft/history bytes in database pages instead of leaving them recoverable. */
            sqlite3_exec(db, "PRAGMA secure_delete=ON;", NULL, NULL, NULL);
            g_dbs[i] = db;
            return (int64_t)(i + 1);
        }
    }
    return 0;
}

const char *kui_test_folder(void) {
    const char *folder = getenv("KESTREL_TEST_FOLDER");
    return folder != NULL && folder[0] != '\0' ? folder : NULL;
}

bool kui_isolated(void) {
    const char *headless = getenv("KUI_HEADLESS");
    return kui_test_folder() != NULL || (headless != NULL && strcmp(headless, "0") != 0);
}

char *kui_app_folder(const char *name) {
    const char *test = kui_test_folder();
    if (test == NULL) return SDL_GetPrefPath("KestrelUI", name);
    char *folder = NULL;
    if (SDL_asprintf(&folder, "%s/%s/", test, name) < 0) return NULL;
    SDL_CreateDirectory(folder);
    return folder;
}

static KuiDb open_app_file(const char *name, const char *override_env, const char *file) {
    const char *override = override_env != NULL ? getenv(override_env) : NULL;
    if (override != NULL && override[0] != '\0') return kui_db_open(override);
    if (kui_isolated() && kui_test_folder() == NULL) return kui_db_open(":memory:");
    char *directory = kui_app_folder(name);
    if (directory == NULL) return 0;
    size_t length = strlen(directory) + strlen(file) + 1;
    char *path = malloc(length);
    KuiDb db = 0;
    if (path != NULL) {
        snprintf(path, length, "%s%s", directory, file);
        db = kui_db_open(path);
        free(path);
    }
    SDL_free(directory);
    return db;
}

KuiDb kui_db_open_app(const char *name, const char *override_env) {
    if (name == NULL || name[0] == '\0') return 0;
    return open_app_file(name, override_env, "state.sqlite3");
}

/* The running program's file name without its folder or .exe, as UTF-8. Declared in internal.h. */
bool program_name(char *out, size_t size) {
    char path[4096];
#if defined(_WIN32)
    wchar_t wide[2048];
    DWORD count = GetModuleFileNameW(NULL, wide, (DWORD)(sizeof(wide) / sizeof(wide[0])));
    if (count == 0 || count >= sizeof(wide) / sizeof(wide[0]) ||
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, path, (int)sizeof(path), NULL, NULL) == 0) return false;
#elif defined(__APPLE__)
    uint32_t length = sizeof(path);
    if (_NSGetExecutablePath(path, &length) != 0) return false;
#else
    ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (length <= 0) return false;
    path[length] = '\0';
#endif
    const char *base = path;
    for (const char *c = path; *c != '\0'; c++) {
        if (*c == '/' || *c == '\\') base = c + 1;
    }
    size_t length_out = strlen(base);
    if (length_out > 4 && SDL_strcasecmp(base + length_out - 4, ".exe") == 0) length_out -= 4;
    if (length_out == 0 || length_out >= size) return false;
    memcpy(out, base, length_out);
    out[length_out] = '\0';
    return true;
}

KuiDb kui_db_preferences(void) {
    static KuiDb preferences;
    char name[256];
    if (db_from(preferences) == NULL && program_name(name, sizeof(name))) {
        preferences = open_app_file(name, "KUI_PREFERENCES_DB", "preferences.sqlite3");
        kui_db_exec(preferences, "CREATE TABLE IF NOT EXISTS kv(key TEXT PRIMARY KEY, value)");
    }
    return preferences;
}

void kui_db_close(KuiDb handle) {
    sqlite3 *db = db_from(handle);
    if (db != NULL) {
        sqlite3_close(db);
        free(g_text[(int)handle - 1]);
        g_text[(int)handle - 1] = NULL;
        g_text_len[(int)handle - 1] = 0;
        free_query((int)handle - 1);
        free_pending(&g_pending[(int)handle - 1]);
        set_db_error((int)handle - 1, NULL);
        g_dbs[(int)handle - 1] = NULL;
    }
}

int kui_db_read_text(KuiDb handle, const char *key) {
    sqlite3 *db = db_from(handle);
    if (db == NULL || key == NULL) return -1;
    int slot = (int)handle - 1;
    free(g_text[slot]);
    g_text[slot] = NULL;
    g_text_len[slot] = 0;
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, "SELECT value FROM kv WHERE key = ?1", -1, &stmt, NULL) != SQLITE_OK)
        return -1;
    sqlite3_bind_text(stmt, 1, key, -1, SQLITE_TRANSIENT);
    int length = -1;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char *value = sqlite3_column_text(stmt, 0);
        int bytes = sqlite3_column_bytes(stmt, 0);
        if (value != NULL) {
            g_text[slot] = malloc((size_t)bytes + 1);
            if (g_text[slot] != NULL) {
                memcpy(g_text[slot], value, (size_t)bytes + 1);
                g_text_len[slot] = length = bytes;
            }
        }
    }
    sqlite3_finalize(stmt);
    return length;
}

int kui_db_read_byte(KuiDb handle, int index) {
    if (db_from(handle) == NULL || index < 0) return 0;
    int slot = (int)handle - 1;
    return index < g_text_len[slot] ? g_text[slot][index] : 0;
}

static void bind_failed(int slot, const char *message) {
    if (g_pending[slot].error == NULL) g_pending[slot].error = message;
}

/* Once a bind has failed, later values are dropped: the next exec or query reports the first
 * failure and runs nothing. */
static void push_value(int slot, KuiDbValue value) {
    KuiDbPending *pending = &g_pending[slot];
    if (pending->error != NULL) {
        free(value.text);
        return;
    }
    if (pending->count == pending->capacity) {
        size_t capacity = pending->capacity == 0 ? 8 : pending->capacity * 2;
        KuiDbValue *values = capacity <= SIZE_MAX / sizeof(*values)
                                 ? realloc(pending->values, capacity * sizeof(*values))
                                 : NULL;
        if (values == NULL) {
            free(value.text);
            bind_failed(slot, "out of memory");
            return;
        }
        pending->values = values;
        pending->capacity = capacity;
    }
    pending->values[pending->count++] = value;
}

void kui_db_bind_text(KuiDb handle, const char *text, double bytes) {
    if (db_from(handle) == NULL) return;
    int slot = (int)handle - 1;
    if (text == NULL) {
        bind_failed(slot, "no text to bind");
        return;
    }
    size_t length = strlen(text);
    if ((double)length != bytes) {
        bind_failed(slot, "text with a zero byte cannot be bound");
        return;
    }
    KuiDbValue value = { .kind = KUI_DB_TEXT, .length = length, .text = malloc(length + 1) };
    if (value.text == NULL) {
        bind_failed(slot, "out of memory");
        return;
    }
    memcpy(value.text, text, length + 1);
    push_value(slot, value);
}

void kui_db_bind_int(KuiDb handle, double value) {
    if (db_from(handle) == NULL) return;
    /* A double holds every integer up to 2^53 exactly, and larger integers can round to a
     * neighbour. NaN fails both comparisons, so it is refused here too. */
    if (!(value > -9007199254740992.0 && value < 9007199254740992.0)) {
        bind_failed((int)handle - 1, "integer outside -9007199254740991 to 9007199254740991");
        return;
    }
    push_value((int)handle - 1, (KuiDbValue){ .kind = KUI_DB_INT, .number = value });
}

void kui_db_bind_real(KuiDb handle, double value) {
    if (db_from(handle) == NULL) return;
    /* SQLite stores NaN as NULL without a message, so refuse it here. */
    if (value != value) {
        bind_failed((int)handle - 1, "NaN cannot be bound as a real");
        return;
    }
    push_value((int)handle - 1, (KuiDbValue){ .kind = KUI_DB_REAL, .number = value });
}

void kui_db_bind_null(KuiDb handle) {
    if (db_from(handle) == NULL) return;
    push_value((int)handle - 1, (KuiDbValue){ .kind = KUI_DB_NULL });
}

/* Prepares the single statement in sql and binds the values to its parameters. Nothing runs
 * here, so a second statement or a wrong count leaves the database unchanged. */
static sqlite3_stmt *prepare_bound(int slot, sqlite3 *db, const char *sql, const KuiDbPending *pending) {
    if (pending->error != NULL) {
        set_db_error(slot, pending->error);
        return NULL;
    }
    sqlite3_stmt *stmt = NULL;
    const char *rest = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, &rest) != SQLITE_OK) {
        set_db_error(slot, sqlite3_errmsg(db));
        return NULL;
    }
    if (stmt == NULL) {
        set_db_error(slot, "values need one SQL statement");
        return NULL;
    }
    sqlite3_stmt *extra = NULL;
    if (sqlite3_prepare_v2(db, rest, -1, &extra, NULL) != SQLITE_OK || extra != NULL) {
        set_db_error(slot, extra != NULL ? "values need exactly one SQL statement" : sqlite3_errmsg(db));
        sqlite3_finalize(extra);
        sqlite3_finalize(stmt);
        return NULL;
    }
    int parameters = sqlite3_bind_parameter_count(stmt);
    if ((size_t)parameters != pending->count) {
        char message[128];
        snprintf(message, sizeof(message), "statement has %d parameters but %zu values were given",
                 parameters, pending->count);
        set_db_error(slot, message);
        sqlite3_finalize(stmt);
        return NULL;
    }
    for (size_t i = 0; i < pending->count; i++) {
        const KuiDbValue *value = &pending->values[i];
        int index = (int)i + 1;
        int rc;
        switch (value->kind) {
        case KUI_DB_TEXT:
            rc = sqlite3_bind_text64(stmt, index, value->text, value->length, SQLITE_TRANSIENT, SQLITE_UTF8);
            break;
        case KUI_DB_INT:
            rc = sqlite3_bind_int64(stmt, index, (sqlite3_int64)value->number);
            break;
        case KUI_DB_REAL:
            rc = sqlite3_bind_double(stmt, index, value->number);
            break;
        default:
            rc = sqlite3_bind_null(stmt, index);
            break;
        }
        if (rc != SQLITE_OK) {
            set_db_error(slot, sqlite3_errmsg(db));
            sqlite3_finalize(stmt);
            return NULL;
        }
    }
    return stmt;
}

static int exec_bound(int slot, sqlite3 *db, const char *sql, const KuiDbPending *pending) {
    sqlite3_stmt *stmt = prepare_bound(slot, db, sql, pending);
    if (stmt == NULL) return -1;
    int rc;
    do {
        rc = sqlite3_step(stmt);
    } while (rc == SQLITE_ROW);
    set_db_error(slot, rc == SQLITE_DONE ? NULL : sqlite3_errmsg(db));
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE ? 0 : -1;
}

int kui_db_exec(KuiDb handle, const char *sql) {
    sqlite3 *db = db_from(handle);
    if (db == NULL) {
        return -1;
    }
    int slot = (int)handle - 1;
    KuiDbPending pending = take_pending(slot);
    int result;
    if (sql == NULL) {
        set_db_error(slot, "no SQL text");
        result = -1;
    } else if (pending.count == 0 && pending.error == NULL) {
        result = sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK ? 0 : -1;
        set_db_error(slot, result == 0 ? NULL : sqlite3_errmsg(db));
    } else {
        result = exec_bound(slot, db, sql, &pending);
    }
    free_pending(&pending);
    return result;
}

int kui_db_put_int(KuiDb handle, const char *key, int value) {
    sqlite3 *db = db_from(handle);
    if (db == NULL || key == NULL) {
        return -1;
    }
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO kv(key, value) VALUES(?1, ?2)", -1,
                           &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, key, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, value);
    int result = sqlite3_step(stmt) == SQLITE_DONE ? 0 : -1;
    sqlite3_finalize(stmt);
    return result;
}

int kui_db_get_int(KuiDb handle, const char *key, int fallback) {
    sqlite3 *db = db_from(handle);
    if (db == NULL || key == NULL) {
        return fallback;
    }
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, "SELECT value FROM kv WHERE key = ?1", -1, &stmt, NULL) !=
        SQLITE_OK) {
        return fallback;
    }
    sqlite3_bind_text(stmt, 1, key, -1, SQLITE_TRANSIENT);
    int value = fallback;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        value = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return value;
}

int kui_db_put_text(KuiDb handle, const char *key, const char *value) {
    sqlite3 *db = db_from(handle);
    if (db == NULL || key == NULL || value == NULL) {
        return -1;
    }
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO kv(key, value) VALUES(?1, ?2)", -1,
                           &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, key, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, value, -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt) == SQLITE_DONE ? 0 : -1;
    sqlite3_finalize(stmt);
    return result;
}

int kui_db_get_text_len(KuiDb handle, const char *key) {
    sqlite3 *db = db_from(handle);
    if (db == NULL || key == NULL) {
        return -1;
    }
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, "SELECT value FROM kv WHERE key = ?1", -1, &stmt, NULL) !=
        SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, key, -1, SQLITE_TRANSIENT);
    int length = -1;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        length = sqlite3_column_bytes(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return length;
}

int kui_db_get_text_byte(KuiDb handle, const char *key, int index) {
    sqlite3 *db = db_from(handle);
    if (db == NULL || key == NULL || index < 0) {
        return 0;
    }
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, "SELECT value FROM kv WHERE key = ?1", -1, &stmt, NULL) !=
        SQLITE_OK) {
        return 0;
    }
    sqlite3_bind_text(stmt, 1, key, -1, SQLITE_TRANSIENT);
    int byte = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char *text = sqlite3_column_text(stmt, 0);
        int length = sqlite3_column_bytes(stmt, 0);
        if (text != NULL && index < length) {
            byte = text[index];
        }
    }
    sqlite3_finalize(stmt);
    return byte;
}

static KuiDb g_default = 0;

int kui_db_open_default(const char *path) {
    if (g_default != 0) {
        kui_db_close(g_default);
        g_default = 0;
    }
    g_default = kui_db_open(path);
    return g_default != 0 ? 0 : -1;
}

void kui_db_close_default(void) {
    if (g_default != 0) {
        kui_db_close(g_default);
        g_default = 0;
    }
}

int kui_db_exec_default(const char *sql) { return kui_db_exec(g_default, sql); }
int kui_db_put_int_default(const char *key, int value) { return kui_db_put_int(g_default, key, value); }
int kui_db_get_int_default(const char *key, int fallback) { return kui_db_get_int(g_default, key, fallback); }
int kui_db_put_text_default(const char *key, const char *value) { return kui_db_put_text(g_default, key, value); }
int kui_db_get_text_len_default(const char *key) { return kui_db_get_text_len(g_default, key); }
int kui_db_get_text_byte_default(const char *key, int index) { return kui_db_get_text_byte(g_default, key, index); }

/* A result built from bound values, in sqlite3_get_table's layout: the column names, then each
 * row. A SQL NULL is a NULL cell, as sqlite3_get_table leaves it. */
typedef struct {
    char **cells;
    size_t count;
    size_t capacity;
    int rows;
    int columns;
} KuiDbTable;

static bool table_add(KuiDbTable *table, char *cell) {
    if (table->count == table->capacity) {
        size_t capacity = table->capacity == 0 ? 64 : table->capacity * 2;
        char **cells = capacity <= SIZE_MAX / sizeof(*cells) ? realloc(table->cells, capacity * sizeof(*cells)) : NULL;
        if (cells == NULL) {
            return false;
        }
        table->cells = cells;
        table->capacity = capacity;
    }
    table->cells[table->count++] = cell;
    return true;
}

/* A NUL-terminated copy of the bytes, or NULL when memory runs out. */
static char *copy_bytes(const void *data, size_t length) {
    char *copy = malloc(length + 1);
    if (copy == NULL) return NULL;
    if (length > 0) memcpy(copy, data, length);
    copy[length] = '\0';
    return copy;
}

static bool table_add_row(KuiDbTable *table, sqlite3_stmt *stmt) {
    int columns = sqlite3_column_count(stmt);
    if (table->rows == 0) {
        table->columns = columns;
        for (int c = 0; c < columns; c++) {
            const char *name = sqlite3_column_name(stmt, c);
            char *cell = name != NULL ? copy_bytes(name, strlen(name)) : NULL;
            if (cell == NULL || !table_add(table, cell)) {
                free(cell);
                return false;
            }
        }
    }
    for (int c = 0; c < columns; c++) {
        char *cell = NULL;
        if (sqlite3_column_type(stmt, c) != SQLITE_NULL) {
            const unsigned char *text = sqlite3_column_text(stmt, c);
            cell = text != NULL ? copy_bytes(text, (size_t)sqlite3_column_bytes(stmt, c)) : NULL;
            if (cell == NULL) {
                return false;
            }
        }
        if (!table_add(table, cell)) {
            free(cell);
            return false;
        }
    }
    table->rows++;
    return true;
}

static int query_bound(int slot, sqlite3 *db, const char *sql, const KuiDbPending *pending) {
    sqlite3_stmt *stmt = prepare_bound(slot, db, sql, pending);
    if (stmt == NULL) return -1;
    KuiDbTable table = { 0 };
    bool ok = true;
    int rc = sqlite3_step(stmt);
    while (ok && rc == SQLITE_ROW) {
        ok = table_add_row(&table, stmt);
        if (ok) rc = sqlite3_step(stmt);
    }
    if (!ok) {
        set_db_error(slot, "out of memory");
    } else if (rc != SQLITE_DONE) {
        set_db_error(slot, sqlite3_errmsg(db));
        ok = false;
    }
    sqlite3_finalize(stmt);
    if (!ok) {
        free_cells(table.cells, table.count);
        return -1;
    }
    set_db_error(slot, NULL);
    g_query[slot] = table.cells;
    g_query_rows[slot] = table.rows;
    g_query_columns[slot] = table.columns;
    g_query_owned[slot] = true;
    return table.rows;
}

int kui_db_query(KuiDb handle, const char *sql) {
    sqlite3 *db = db_from(handle);
    if (db == NULL) return -1;
    int slot = (int)handle - 1;
    KuiDbPending pending = take_pending(slot);
    free_query(slot);
    int rows = -1;
    if (sql == NULL) {
        set_db_error(slot, "no SQL text");
    } else if (pending.count == 0 && pending.error == NULL) {
        char *error = NULL;
        if (sqlite3_get_table(db, sql, &g_query[slot], &g_query_rows[slot], &g_query_columns[slot], &error) == SQLITE_OK) {
            set_db_error(slot, NULL);
            rows = g_query_rows[slot];
        } else {
            set_db_error(slot, sqlite3_errmsg(db));
            if (error != NULL) sqlite3_free(error);
            free_query(slot);
        }
    } else {
        rows = query_bound(slot, db, sql, &pending);
    }
    free_pending(&pending);
    return rows;
}

int kui_db_error_len(KuiDb handle) {
    if (db_from(handle) == NULL || g_error[(int)handle - 1] == NULL) return 0;
    return (int)strlen(g_error[(int)handle - 1]);
}

int kui_db_error_byte(KuiDb handle, int index) {
    if (index < 0 || index >= kui_db_error_len(handle)) return 0;
    return (unsigned char)g_error[(int)handle - 1][index];
}

int kui_db_query_columns(KuiDb handle) {
    int slot = (int)handle - 1;
    return slot >= 0 && slot < KUI_DB_MAX ? g_query_columns[slot] : 0;
}

int kui_db_query_text_len(KuiDb handle, int row, int column) {
    int slot = (int)handle - 1;
    if (slot < 0 || slot >= KUI_DB_MAX || g_query[slot] == NULL) return -1;
    if (row < 0 || row >= g_query_rows[slot] || column < 0 || column >= g_query_columns[slot]) return -1;
    const char *value = g_query[slot][(row + 1) * g_query_columns[slot] + column];
    return value != NULL ? (int)strlen(value) : 0;
}

int kui_db_query_text_byte(KuiDb handle, int row, int column, int index) {
    int length = kui_db_query_text_len(handle, row, column);
    if (length < 0 || index < 0 || index >= length) return 0;
    int slot = (int)handle - 1;
    return (unsigned char)g_query[slot][(row + 1) * g_query_columns[slot] + column][index];
}

int64_t kui_db_query_int(KuiDb handle, int row, int column) {
    int slot = (int)handle - 1;
    if (slot < 0 || slot >= KUI_DB_MAX || g_query[slot] == NULL) return 0;
    if (row < 0 || row >= g_query_rows[slot] || column < 0 || column >= g_query_columns[slot]) return 0;
    const char *value = g_query[slot][(row + 1) * g_query_columns[slot] + column];
    return value != NULL ? (int64_t)strtoll(value, NULL, 10) : 0;
}

const char *kui_db_query_text(KuiDb handle, int row, int column) {
    int slot = (int)handle - 1;
    if (slot < 0 || slot >= KUI_DB_MAX || g_query[slot] == NULL) return "";
    if (row < 0 || row >= g_query_rows[slot] || column < 0 || column >= g_query_columns[slot]) return "";
    const char *value = g_query[slot][(row + 1) * g_query_columns[slot] + column];
    return value != NULL ? value : "";
}
