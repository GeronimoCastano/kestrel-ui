/* What an app asks of the system: sharing, photos, the place it is at. Some answers come later, on any
 * thread, and wait here until the app reads them after KUI_EVENT_ANSWER. */
#include "internal.h"
#include "kui/kui.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct Answer {
    struct Answer *next;
    int id, state;
    char text[];
} Answer;

static struct {
    SDL_SpinLock lock;
    Answer *first, *last;
    Answer *current;
    SDL_AtomicInt asked;
} g_answers;

/* Ids stay positive, so 0 can mean that nothing was asked. */
int kui_answer_open(void) { return (SDL_AddAtomicInt(&g_answers.asked, 1) & 0x3fffffff) + 1; }

void kui_answer_push(KuiApp app, int id, int state, const char *text) {
    if (kui_biometry_answered(app, id, state, text)) return;
    size_t size = strlen(text != NULL ? text : "") + 1;
    Answer *answer = SDL_malloc(sizeof(*answer) + size);
    if (answer == NULL) return;
    answer->next = NULL;
    answer->id = id;
    answer->state = state;
    memcpy(answer->text, text != NULL ? text : "", size);
    SDL_LockSpinlock(&g_answers.lock);
    if (g_answers.last != NULL) g_answers.last->next = answer;
    else g_answers.first = answer;
    g_answers.last = answer;
    SDL_UnlockSpinlock(&g_answers.lock);
    kui_app_post_answer(app);
}

/* "%f" writes a comma for the point in some languages, so whole numbers make up the text. */
void kui_answer_place(KuiApp app, int id, double latitude, double longitude, double metres) {
    char text[96];
    long long parts[] = {llround(fabs(latitude) * 1e8), llround(fabs(longitude) * 1e8), llround(fmax(0.0, metres) * 10)};
    SDL_snprintf(text, sizeof(text), "%s%lld.%08lld %s%lld.%08lld %lld.%lld", latitude < 0 ? "-" : "", parts[0] / 100000000,
                 parts[0] % 100000000, longitude < 0 ? "-" : "", parts[1] / 100000000, parts[1] % 100000000, parts[2] / 10,
                 parts[2] % 10);
    kui_answer_push(app, id, KUI_ANSWER_GIVEN, text);
}

int kui_answer_next(void) {
    SDL_free(g_answers.current);
    SDL_LockSpinlock(&g_answers.lock);
    g_answers.current = g_answers.first;
    if (g_answers.current != NULL) g_answers.first = g_answers.current->next;
    if (g_answers.first == NULL) g_answers.last = NULL;
    SDL_UnlockSpinlock(&g_answers.lock);
    return g_answers.current != NULL ? g_answers.current->id : 0;
}

int kui_answer_state(void) { return g_answers.current != NULL ? g_answers.current->state : KUI_ANSWER_CLOSED; }

int kui_answer_length(void) { return g_answers.current != NULL ? (int)strlen(g_answers.current->text) : 0; }

int kui_answer_byte(int index) {
    if (index < 0 || index >= kui_answer_length()) return 0;
    return (unsigned char)g_answers.current->text[index];
}

static KuiAppRec *asking(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app != NULL) app->native_error[0] = '\0';
    return app;
}

void kui_system_error(KuiAppRec *app, const char *why) {
    SDL_strlcpy(app->native_error, why, sizeof(app->native_error));
}

static bool finish(KuiAppRec *app, bool done, const char *why) {
    if (!done && app->native_error[0] == '\0') kui_system_error(app, why);
    return done;
}

/* A test's answer stands for the person's: an empty one closes the question, and one that starts with
 * "error:" fails it. Without an answer the question closes too, as if nobody were there. */
static const char *script_said(KuiAppRec *app) {
    KuiAppRec *first = kui_window_first(app);
    return first->menu_answer_next < first->menu_answer_count ? first->menu_answers[first->menu_answer_next++] : "";
}

static int scripted(KuiAppRec *app, KuiApp handle) {
    int id = kui_answer_open();
    const char *said = script_said(app);
    bool failed = strncmp(said, "error:", 6) == 0;
    kui_answer_push(handle, id, failed ? KUI_ANSWER_FAILED : said[0] != '\0' ? KUI_ANSWER_GIVEN : KUI_ANSWER_CLOSED,
                    failed ? said + 6 : said);
    return id;
}

bool kui_share(KuiApp handle, const char *text, const char *files) {
    KuiAppRec *app = asking(handle);
    if (app == NULL) return false;
    if (text == NULL) text = "";
    if (files == NULL) files = "";
    if (text[0] == '\0' && files[0] == '\0') return finish(app, false, "there is nothing to share");
    if (app->headless) {
        /* A test reads what the app gave away. */
        SDL_snprintf(app->last_shared, sizeof(app->last_shared), "%s%s%s", text,
                     text[0] != '\0' && files[0] != '\0' ? "\n" : "", files);
        return true;
    }
    return finish(app, kui_system_share(app, text, files), "this system could not share it");
}

bool kui_print(KuiAppRec *app, const KuiPrintJob *job) {
    app->native_error[0] = '\0';
    if (app->headless) {
        SDL_snprintf(app->last_shared, sizeof(app->last_shared), "%s", job->title);
        return true;
    }
    return finish(app, kui_system_print(app, job), "this system could not print");
}

int kui_shared_byte(KuiApp handle, int index) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || index < 0 || (size_t)index >= strlen(app->last_shared)) return 0;
    return (unsigned char)app->last_shared[index];
}

int kui_pick_photos(KuiApp handle, int limit) {
    KuiAppRec *app = asking(handle);
    if (app == NULL || limit < 1) return 0;
    if (app->headless) return scripted(app, handle);
    int id = kui_answer_open();
    return finish(app, kui_system_photos(app, id, limit), "this system could not show photos") ? id : 0;
}

int kui_pick_files(KuiApp handle, const char *extensions, int limit) {
    KuiAppRec *app = asking(handle);
    if (app == NULL || limit < 1) return 0;
    if (app->headless) return scripted(app, handle);
    int id = kui_answer_open();
    return finish(app, kui_system_files(app, id, extensions != NULL ? extensions : "", limit),
                  "this system could not show files") ? id : 0;
}

void kui_save_finish(KuiApp app, int id, const char *path, int state, const char *text) {
    char *folder = SDL_strdup(path);
    char *end = folder != NULL ? strrchr(folder, '/') : NULL;
    SDL_RemovePath(path);
    /* A folder that holds anything else stays. */
    if (end != NULL && end != folder) {
        *end = '\0';
        SDL_RemovePath(folder);
    }
    SDL_free(folder);
    kui_answer_push(app, id, state, text);
}

/* Puts the file where the person said, and answers. */
static void save_to(KuiApp app, int id, const char *path, const char *target) {
    bool saved = SDL_CopyFile(path, target);
    kui_save_finish(app, id, path, saved ? KUI_ANSWER_GIVEN : KUI_ANSWER_FAILED, saved ? "yes" : SDL_GetError());
}

int kui_save_file(KuiApp handle, const char *path) {
    KuiAppRec *app = asking(handle);
    if (app == NULL || path == NULL || path[0] == '\0') return 0;
    int id = kui_answer_open();
    if (app->headless) {
        /* A test's answer is the place. */
        const char *said = script_said(app);
        if (strncmp(said, "error:", 6) == 0) kui_save_finish(handle, id, path, KUI_ANSWER_FAILED, said + 6);
        else if (said[0] == '\0') kui_save_finish(handle, id, path, KUI_ANSWER_CLOSED, "");
        else save_to(handle, id, path, said);
        return id;
    }
    return finish(app, kui_system_save(app, id, path), "this system could not ask where to save") ? id : 0;
}

int kui_locate(KuiApp handle) {
    KuiAppRec *app = asking(handle);
    if (app == NULL) return 0;
    if (app->headless) return scripted(app, handle);
    int id = kui_answer_open();
    return finish(app, kui_system_locate(app, id), "this system cannot tell where it is") ? id : 0;
}

int kui_unlock(KuiApp handle, const char *reason) {
    KuiAppRec *app = asking(handle);
    if (app == NULL) return 0;
    if (reason == NULL || reason[0] == '\0') {
        kui_system_error(app, "Say what the person unlocks.");
        return 0;
    }
    if (app->headless) return scripted(app, handle);
    int id = kui_answer_open();
    return finish(app, kui_system_unlock(app, id, reason), "this system cannot check who is using it") ? id : 0;
}

/* Messages of headless apps, for tests, oldest first. */
typedef struct Kept {
    struct Kept *next;
    KuiApp app;
    char *field[6];
} Kept;
static Kept *g_kept;

static bool forget(KuiApp app, const char *key) {
    for (Kept **at = &g_kept; *at != NULL; at = &(*at)->next) {
        Kept *kept = *at;
        if (kept->app != app || strcmp(kept->field[3], key) != 0) continue;
        *at = kept->next;
        for (int i = 0; i < 6; i++) SDL_free(kept->field[i]);
        SDL_free(kept);
        return true;
    }
    return false;
}

static bool keep(KuiApp app, const KuiNotice *notice) {
    char at[32], days[12];
    SDL_snprintf(at, sizeof(at), "%lld", (long long)notice->at);
    SDL_snprintf(days, sizeof(days), "%d", notice->days);
    const char *fields[6] = {notice->title, notice->body, notice->link, notice->key, at, days};
    Kept *kept = SDL_calloc(1, sizeof(*kept)), **end = &g_kept;
    if (kept == NULL) return false;
    kept->app = app;
    for (int i = 0; i < 6; i++) kept->field[i] = SDL_strdup(fields[i]);
    while (*end != NULL) end = &(*end)->next;
    *end = kept;
    return true;
}

static const char *kept_field(KuiApp app, int index, int field) {
    if (index < 0 || field < 0 || field > 5) return NULL;
    for (Kept *kept = g_kept; kept != NULL; kept = kept->next)
        if (kept->app == app && index-- == 0) return kept->field[field];
    return NULL;
}

int kui_notice_length(KuiApp app, int index, int field) {
    const char *text = kept_field(app, index, field);
    return text != NULL ? (int)strlen(text) : -1;
}

int kui_notice_byte(KuiApp app, int index, int field, int byte) {
    return byte >= 0 && byte < kui_notice_length(app, index, field) ? (unsigned char)kept_field(app, index, field)[byte] : 0;
}

double kui_notice_next(double at, int days, double after) {
    time_t start = (time_t)at;
    struct tm first;
    if (days < 1) return at;
#if defined(_WIN32)
    if (localtime_s(&first, &start) != 0) return at;
#else
    if (localtime_r(&start, &first) == NULL) return at;
#endif
    /* Two steps early, because a day can have 23 or 25 hours. */
    long long steps = (long long)floor((after - at) / (days * 86400.0)) - 2;
    for (;; steps++) {
        struct tm next = first;
        next.tm_mday += (int)(steps * days);
        next.tm_isdst = -1;
        time_t moment = mktime(&next);
        if (moment == (time_t)-1) return at;
        if ((double)moment > after) return (double)moment;
    }
}

bool kui_native_notify(KuiApp handle, const char *title, const char *body, const char *link, const char *key, double at, int days) {
    static SDL_AtomicInt sent;
    char own[32];
    KuiAppRec *app = asking(handle);
    if (app == NULL) return false;
    KuiNotice notice = {title != NULL ? title : "", body != NULL ? body : "", link != NULL ? link : "", key, at, days};
    if (notice.title[0] == '\0' && notice.body[0] == '\0') return finish(app, false, "the notification has no text");
    if (key == NULL || key[0] == '\0') {
        /* Unique across launches, since a message may outlive this one. */
        SDL_snprintf(own, sizeof(own), "%llx.%x", (unsigned long long)time(NULL), (unsigned)SDL_AddAtomicInt(&sent, 1));
        notice.key = own;
    }
    if (days != 0 && days != 1 && days != 7) return finish(app, false, "a notification comes back every day or every week");
    if (days != 0 && !(at > 0 && at < 1e11)) return finish(app, false, "a notification that comes back needs a time");
    if (days != 0) notice.at = kui_notice_next(at, days, (double)time(NULL));
    /* A time that has passed means now. */
    else if (!(at > (double)time(NULL))) notice.at = 0;
    if (app->headless) {
        forget(handle, notice.key);
        return keep(handle, &notice);
    }
    return finish(app, kui_system_notify(app, &notice), "this system could not show a notification");
}

bool kui_native_notify_cancel(KuiApp handle, const char *key) {
    KuiAppRec *app = asking(handle);
    if (app == NULL) return false;
    if (key == NULL || key[0] == '\0') return finish(app, false, "the notification has no key");
    if (app->headless) {
        forget(handle, key);
        return true;
    }
    return finish(app, kui_system_notify_cancel(app, key), "this system could not take the notification back");
}

bool kui_skip_backup(const char *path) { return path != NULL && path[0] != '\0' && kui_system_skip_backup(path); }

int kui_pick_folder(KuiApp handle) {
    KuiAppRec *app = asking(handle);
    if (app == NULL) return 0;
    if (app->headless) return scripted(app, handle);
    int id = kui_answer_open();
    return finish(app, kui_system_folder(app, id), "this system could not show folders") ? id : 0;
}

bool kui_preview(KuiApp handle, const char *path) {
    KuiAppRec *app = asking(handle);
    if (app == NULL) return false;
    SDL_PathInfo info;
    if (path == NULL || !SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE) return finish(app, false, "there is no such file");
    if (app->headless) {
        SDL_snprintf(app->last_shared, sizeof(app->last_shared), "%s", path);
        return true;
    }
    return finish(app, kui_system_preview(app, path), "this system could not show the file");
}

bool kui_pdf_text(const char *from, const char *to) { return from != NULL && to != NULL && kui_system_pdf_text(from, to); }

int kui_pdf_page(const char *from, int page, const char *to, int longest) {
    return from != NULL && to != NULL && page >= 0 && longest > 0 && longest <= 8192 ? kui_system_pdf_page(from, page, to, longest) : 0;
}

double kui_text_scale(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return 1.0;
    app = kui_window_first(app);
    return app->text_scale_given > 0.0 ? app->text_scale_given : app->headless ? 1.0 : kui_system_text_scale();
}

void kui_text_scale_set(KuiApp handle, double scale) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app != NULL) kui_window_first(app)->text_scale_given = scale;
}

int kui_network(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return KUI_NETWORK_UNKNOWN;
    app = kui_window_first(app);
    return app->network_given != 0 || app->headless ? app->network_given : kui_system_network(app->handle);
}

void kui_network_set(KuiApp handle, int state) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app != NULL) kui_window_first(app)->network_given = state;
}

#if !defined(__APPLE__)
bool kui_system_pdf_text(const char *from, const char *to) {
    (void)from; (void)to;
    return false;
}
int kui_system_pdf_page(const char *from, int page, const char *to, int longest) {
    (void)from; (void)page; (void)to; (void)longest;
    return 0;
}
double kui_system_text_scale(void) { return 1.0; }
int kui_system_network(KuiApp app) {
    (void)app;
    return KUI_NETWORK_UNKNOWN;
}
#if defined(SDL_PLATFORM_ANDROID)
bool kui_system_folder(KuiAppRec *app, int id) {
    (void)id;
    kui_system_error(app, "Android gives an app no folder of files");
    return false;
}
#endif
/* A space or a # in a path would end the address early. */
bool kui_system_preview(KuiAppRec *app, const char *path) {
#if defined(SDL_PLATFORM_ANDROID)
    (void)path;
    kui_system_error(app, "share the file on Android, where another app shows it");
    return false;
#else
    (void)app;
    size_t room = strlen(path) * 3 + 9, at;
    char *address = SDL_malloc(room);
    if (address == NULL) return false;
    at = SDL_strlcpy(address, path[0] == '/' ? "file://" : "file:///", room);
    for (const unsigned char *c = (const unsigned char *)path; *c != 0; c++) {
        if (SDL_isalnum(*c) || strchr("/:-._~", *c) != NULL) address[at++] = (char)*c;
        else if (*c == '\\') address[at++] = '/';
        else at += (size_t)SDL_snprintf(address + at, room - at, "%%%02X", *c);
    }
    address[at] = '\0';
    bool opened = SDL_OpenURL(address);
    SDL_free(address);
    return opened;
#endif
}
#endif

bool kui_picture_shrink(const char *from, const char *to, int longest) { return kui_picture_smaller(from, to, longest); }

int kui_native_notify_allowed(KuiApp handle, bool ask) {
    KuiAppRec *app = asking(handle);
    if (app == NULL) return 0;
    if (app->headless) return scripted(app, handle);
    int id = kui_answer_open();
    return finish(app, kui_system_notify_allowed(app, id, ask), "this system shows no notifications") ? id : 0;
}

#if defined(SDL_PLATFORM_WINDOWS) || defined(SDL_PLATFORM_LINUX) || defined(SDL_PLATFORM_UNIX)
/* Opens the pages in the program that shows PDF files, for a system without a print dialog of its own. The folder is
 * the person's, because other people may read a shared one. */
bool kui_print_open(KuiAppRec *app, const KuiPrintJob *job) {
    char *folder = SDL_GetPrefPath(NULL, "kestrel-print"), *path = NULL;
    int count = 0;
    if (folder == NULL) return false;
    /* The pages of earlier runs have been read by now. */
    char **old = SDL_GlobDirectory(folder, "*.pdf", 0, &count);
    for (int i = 0; old != NULL && i < count; i++) {
        SDL_PathInfo info;
        SDL_Time now = 0;
        char *each = NULL;
        SDL_GetCurrentTime(&now);
        if (SDL_asprintf(&each, "%s%s", folder, old[i]) > 0 && SDL_GetPathInfo(each, &info) &&
            now - info.modify_time > (SDL_Time)SDL_SECONDS_TO_NS(24 * 60 * 60)) SDL_RemovePath(each);
        SDL_free(each);
    }
    SDL_free(old);
    bool opened = SDL_asprintf(&path, "%spages-%llx.pdf", folder, (unsigned long long)SDL_GetPerformanceCounter()) > 0 &&
                  SDL_SaveFile(path, job->pdf, job->size) && SDL_OpenURL(path);
    if (!opened) kui_system_error(app, "no program shows PDF files");
    SDL_free(path);
    SDL_free(folder);
    return opened;
}
#endif

#if !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
/* Desktop systems show photos in their file dialog. The filter has to live until the dialog answers. */
typedef struct {
    KuiApp app;
    int id, limit;
    SDL_DialogFileFilter filter;
    char extensions[];
} Choice;

static void SDLCALL files_chosen(void *data, const char *const *paths, int filter) {
    (void)filter;
    Choice *choice = data;
    size_t size = 1;
    int count = 0;
    while (paths != NULL && paths[count] != NULL && count < choice->limit) size += strlen(paths[count++]) + 1;
    char *lines = SDL_calloc(1, size);
    for (int i = 0; lines != NULL && i < count; i++) {
        if (i > 0) SDL_strlcat(lines, "\n", size);
        SDL_strlcat(lines, paths[i], size);
    }
    if (paths == NULL) kui_answer_push(choice->app, choice->id, KUI_ANSWER_FAILED, SDL_GetError());
    else kui_answer_push(choice->app, choice->id, count > 0 ? KUI_ANSWER_GIVEN : KUI_ANSWER_CLOSED, lines);
    SDL_free(lines);
    SDL_free(choice);
}

static bool choose(KuiAppRec *app, int id, int limit, const char *name, const char *extensions, const char *folder) {
    size_t size = strlen(extensions) + 1;
    Choice *choice = SDL_calloc(1, sizeof(*choice) + size);
    if (choice == NULL) return false;
    choice->app = app->handle;
    choice->id = id;
    choice->limit = limit;
    SDL_memcpy(choice->extensions, extensions, size);
    choice->filter = (SDL_DialogFileFilter){name != NULL ? name : choice->extensions, choice->extensions};
    SDL_ShowOpenFileDialog(files_chosen, choice, app->window, &choice->filter, size > 1 ? 1 : 0, folder, limit > 1);
    return true;
}

bool kui_system_photos(KuiAppRec *app, int id, int limit) {
    return choose(app, id, limit, "Images", "png;jpg;jpeg;heic;heif;webp;gif;bmp;tif;tiff",
                  SDL_GetUserFolder(SDL_FOLDER_PICTURES));
}

bool kui_system_folder(KuiAppRec *app, int id) {
    Choice *choice = SDL_calloc(1, sizeof(*choice) + 1);
    if (choice == NULL) return false;
    choice->app = app->handle;
    choice->id = id;
    choice->limit = 1;
    SDL_ShowOpenFolderDialog(files_chosen, choice, app->window, NULL, false);
    return true;
}

bool kui_system_files(KuiAppRec *app, int id, const char *extensions, int limit) {
    return choose(app, id, limit, NULL, extensions, NULL);
}

typedef struct {
    KuiApp app;
    int id;
    SDL_DialogFileFilter filter;
    char path[];
} Saving;

static void SDLCALL place_chosen(void *data, const char *const *paths, int filter) {
    (void)filter;
    Saving *saving = data;
    if (paths == NULL) kui_save_finish(saving->app, saving->id, saving->path, KUI_ANSWER_FAILED, SDL_GetError());
    else if (paths[0] == NULL) kui_save_finish(saving->app, saving->id, saving->path, KUI_ANSWER_CLOSED, "");
    else save_to(saving->app, saving->id, saving->path, paths[0]);
    SDL_free(saving);
}

bool kui_system_save(KuiAppRec *app, int id, const char *path) {
    size_t size = strlen(path) + 1;
    Saving *saving = SDL_calloc(1, sizeof(*saving) + size);
    if (saving == NULL) return false;
    saving->app = app->handle;
    saving->id = id;
    SDL_memcpy(saving->path, path, size);
    const char *slash = strrchr(saving->path, '/');
    const char *name = slash != NULL ? slash + 1 : saving->path;
    const char *dot = strrchr(name, '.');
    bool typed = dot != NULL && dot != name && dot[1] != '\0';
    saving->filter = (SDL_DialogFileFilter){typed ? dot + 1 : "", typed ? dot + 1 : ""};
    SDL_ShowSaveFileDialog(place_chosen, saving, app->window, &saving->filter, typed ? 1 : 0, name);
    return true;
}
#endif
