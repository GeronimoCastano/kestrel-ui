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

static sqlite3 *db_from(KuiDb handle) {
    int index = (int)handle - 1;
    if (index < 0 || index >= KUI_DB_MAX) {
        return NULL;
    }
    return g_dbs[index];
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

static KuiDb open_app_file(const char *name, const char *override_env, const char *file) {
    const char *override = override_env != NULL ? getenv(override_env) : NULL;
    if (override != NULL && override[0] != '\0') return kui_db_open(override);
    const char *headless = getenv("KUI_HEADLESS");
    if (headless != NULL && strcmp(headless, "0") != 0) return kui_db_open(":memory:");
    char *directory = SDL_GetPrefPath("KestrelUI", name);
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

/* The running program's file name without its folder or .exe, as UTF-8. */
static bool program_name(char *out, size_t size) {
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
        if (g_query[(int)handle - 1] != NULL) sqlite3_free_table(g_query[(int)handle - 1]);
        g_query[(int)handle - 1] = NULL;
        g_query_rows[(int)handle - 1] = 0;
        g_query_columns[(int)handle - 1] = 0;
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

int kui_db_exec(KuiDb handle, const char *sql) {
    sqlite3 *db = db_from(handle);
    if (db == NULL || sql == NULL) {
        return -1;
    }
    return sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK ? 0 : -1;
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

int kui_db_query(KuiDb handle, const char *sql) {
    sqlite3 *db = db_from(handle);
    if (db == NULL || sql == NULL) return -1;
    int slot = (int)handle - 1;
    if (g_query[slot] != NULL) sqlite3_free_table(g_query[slot]);
    g_query[slot] = NULL;
    g_query_rows[slot] = 0;
    g_query_columns[slot] = 0;
    char *error = NULL;
    if (sqlite3_get_table(db, sql, &g_query[slot], &g_query_rows[slot], &g_query_columns[slot], &error) != SQLITE_OK) {
        if (error != NULL) sqlite3_free(error);
        if (g_query[slot] != NULL) sqlite3_free_table(g_query[slot]);
        g_query[slot] = NULL;
        return -1;
    }
    return g_query_rows[slot];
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
