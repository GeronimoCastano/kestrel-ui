/* Input kinds: the props an app sets, and the platform keyboard and autofill they ask for. */
#include "../src/internal.h"
#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#if !defined(_WIN32)
#include <sys/stat.h>
#endif

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("Input kind", 200, 80, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode email = kui_node(app, KUI_INPUT, root, "email");
    kui_node_f32(app, email, KUI_PROP_INPUT_TYPE, KUI_INPUT_EMAIL);
    kui_node_f32(app, email, KUI_PROP_INPUT_CAPITALIZATION, 3.0);
    kui_node_f32(app, email, KUI_PROP_INPUT_AUTOCORRECT, 0.0);
    kui_node_f32(app, email, KUI_PROP_INPUT_ANDROID_TYPE, 0x21);
    KuiNodeRec *record_email = &kui_internal_app(app)->nodes[1];
    CHECK(record_email->style.input_type == KUI_INPUT_EMAIL);
    CHECK(record_email->style.input_capitalization == 3);
    CHECK(record_email->style.input_autocorrect == 0);
    CHECK(record_email->style.input_android_type == 0x21);

    /* The keyboard and autofill type each kind asks the platform for. */
    CHECK(kui_text_input_type(KUI_INPUT_TEXT, false) == SDL_TEXTINPUT_TYPE_TEXT);
    CHECK(kui_text_input_type(KUI_INPUT_EMAIL, false) == SDL_TEXTINPUT_TYPE_TEXT_EMAIL);
    CHECK(kui_text_input_type(KUI_INPUT_USERNAME, false) == SDL_TEXTINPUT_TYPE_TEXT_USERNAME);
    CHECK(kui_text_input_type(KUI_INPUT_NAME, false) == SDL_TEXTINPUT_TYPE_TEXT_NAME);
    CHECK(kui_text_input_type(KUI_INPUT_PASSWORD, true) == SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN);
    CHECK(kui_text_input_type(KUI_INPUT_PASSWORD, false) == SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_VISIBLE);
    CHECK(kui_text_input_type(KUI_INPUT_PIN, true) == SDL_TEXTINPUT_TYPE_NUMBER_PASSWORD_HIDDEN);
    CHECK(kui_text_input_type(KUI_INPUT_NUMBER, false) == SDL_TEXTINPUT_TYPE_NUMBER);
    CHECK(kui_text_input_type(KUI_INPUT_CARD_NUMBER, false) == SDL_TEXTINPUT_TYPE_NUMBER);

    /* Android reads the exact InputType, which is where phone pads and card fields come from. */
    CHECK(kui_text_input_android_type(KUI_INPUT_PHONE, false) == 0x00000003);
    CHECK(kui_text_input_android_type(KUI_INPUT_EMAIL, false) == 0x00000021);
    CHECK(kui_text_input_android_type(KUI_INPUT_CARD_NUMBER, false) == 0x00000002);
    CHECK(kui_text_input_android_type(KUI_INPUT_TEXT, false) == 0);
    CHECK(kui_text_input_android_type(KUI_INPUT_NUMBER, false) == 0x00003002);
    CHECK(kui_text_input_android_type(KUI_INPUT_SEARCH, false) == 0x00000001);
    CHECK(kui_text_input_type(KUI_INPUT_ONE_TIME_CODE, false) == SDL_TEXTINPUT_TYPE_NUMBER_PASSWORD_VISIBLE);

    /* Reading a data file reaches the app as bytes, so nothing C-shaped crosses to Kestrel. */
    const char *path = "/tmp/kui-text-file.txt";
    FILE *file = fopen(path, "wb");
    CHECK(file != NULL);
    if (file != NULL) {
        fputs("one\ntwo", file);
        fclose(file);
    }
    CHECK(kui_text_file_load(app, path));
    CHECK(kui_text_file_length(app) == 7);
    CHECK(kui_text_file_byte(app, 0) == 'o');
    CHECK(kui_text_file_byte(app, 3) == '\n');
    CHECK(kui_text_file_byte(app, 7) == -1);
    remove(path);

    /* Saving is portable: replacement is atomic, a shorter write truncates the old content, and a
     * missing directory or null text reports failure instead of replacing the target. */
    const char *saved = "/tmp/kui-save-text-test.txt";
    CHECK(!kui_text_file_save(app, saved, NULL));
    CHECK(!kui_text_file_save(app, NULL, "text"));
    CHECK(!kui_text_file_save(app, "/tmp/kui-missing-directory-r75/out.txt", "text"));
    CHECK(kui_text_file_save(app, saved, "first payload\n"));
    CHECK(kui_text_file_load(app, saved));
    CHECK(kui_text_file_length(app) == (int)strlen("first payload\n"));
    CHECK(kui_text_file_save(app, saved, "two"));
    CHECK(kui_text_file_load(app, saved));
    CHECK(kui_text_file_length(app) == 3);
    CHECK(kui_text_file_byte(app, 0) == 't' && kui_text_file_byte(app, 3) == -1);
    FILE *leftover = fopen("/tmp/kui-save-text-test.txt.tmp", "rb");
    CHECK(leftover == NULL);
    if (leftover != NULL) fclose(leftover);
    remove(saved);

    /* The data folder is created on demand, ends in a slash and honors the isolated test override. */
    setenv("KUI_DATA_DIR", "/tmp/kui-data-r75", 1);
    char folder[128] = {0};
    for (int i = 0; i < (int)sizeof(folder) - 1; i++) {
        int byte = kui_data_dir_byte("storage-test", i);
        if (byte < 0) break;
        folder[i] = (char)byte;
    }
    CHECK(strcmp(folder, "/tmp/kui-data-r75/") == 0);
    char nested[200];
    snprintf(nested, sizeof(nested), "%sproof.txt", folder);
    CHECK(kui_text_file_save(app, nested, "persistent proof"));
    CHECK(kui_text_file_load(app, nested));
    CHECK(kui_text_file_length(app) == (int)strlen("persistent proof"));
    CHECK(kui_text_file_byte(app, 0) == 'p' && kui_text_file_byte(app, 16) == -1);
    CHECK(!kui_text_file_save(app, folder, "cannot replace a directory"));
    remove(nested);
    unsetenv("KUI_DATA_DIR");

    /* Every engine SQLite profile enables secure_delete and erased payload bytes do not remain in the file. */
    const char *secure_path = "/tmp/kui-secure-delete-r102.sqlite3";
    remove(secure_path);
    KuiDb secure = kui_db_open(secure_path);
    CHECK(secure != 0);
    CHECK(kui_db_exec(secure, "CREATE TABLE t(v TEXT)") == 0);
    CHECK(kui_db_exec(secure, "INSERT INTO t VALUES('KESTREL_ERASED_SECRET_MARKER_123456789')") == 0);
    CHECK(kui_db_query(secure, "PRAGMA secure_delete;") >= 0);
    CHECK(kui_db_query_int(secure, 0, 0) == 1);
#if !defined(_WIN32)
    /* An active rollback journal carries the pending writes and must inherit the owner-only profile mode. */
    CHECK(kui_db_exec(secure, "BEGIN IMMEDIATE") == 0);
    CHECK(kui_db_exec(secure, "UPDATE t SET v='updated in transaction'") == 0);
    char journal_path[256];
    snprintf(journal_path, sizeof(journal_path), "%s-journal", secure_path);
    struct stat journal_status;
    CHECK(stat(journal_path, &journal_status) == 0);
    CHECK((journal_status.st_mode & 0777) == 0600);
    CHECK(kui_db_exec(secure, "ROLLBACK") == 0);
#endif
    CHECK(kui_db_exec(secure, "DELETE FROM t") == 0);
    kui_db_close(secure);
    FILE *raw = fopen(secure_path, "rb");
    CHECK(raw != NULL);
    if (raw != NULL) {
        char bytes[4096];
        size_t got = fread(bytes, 1, sizeof(bytes), raw);
        int found = 0;
        const char *marker = "KESTREL_ERASED_SECRET_MARKER";
        size_t marker_len = strlen(marker);
        for (size_t i = 0; i + marker_len <= got; i++) {
            if (memcmp(bytes + i, marker, marker_len) == 0) { found = 1; break; }
        }
        CHECK(!found);
        fclose(raw);
    }
    remove(secure_path);

    kui_frame_end(app);
    kui_app_destroy(app);
    if (failures != 0) {
        fprintf(stderr, "%d input kind check(s) failed\n", failures);
        return 1;
    }
    printf("input kind tests passed\n");
    return 0;
}
