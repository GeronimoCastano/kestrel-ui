#include "internal.h"
#include "kui/kui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* What an app asks of the system. Answers wait in line until the app reads them, and a headless app keeps
 * what it shared and sent. On Windows the test also speaks to the system's own interfaces. */

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

static bool answer_is(int id, int state, const char *expected) {
    char text[256];
    int next = kui_answer_next(), length = kui_answer_length();
    CHECK(length < (int)sizeof(text));
    for (int i = 0; i < length; i++) text[i] = (char)kui_answer_byte(i);
    text[length] = '\0';
    if (next == id && kui_answer_state() == state && strcmp(text, expected) == 0) return true;
    fprintf(stderr, "answer %d state %d \"%s\"\n", next, kui_answer_state(), text);
    return false;
}

static int SDLCALL answers(void *data) {
    int first = *(int *)data;
    for (int i = 0; i < 100; i++) kui_answer_push(0, first + i, KUI_ANSWER_GIVEN, "a");
    return 0;
}

static void test_answers(KuiApp app) {
    CHECK(kui_answer_next() == 0);
    CHECK(kui_answer_byte(0) == 0);
    kui_answer_push(app, 7, KUI_ANSWER_GIVEN, "/a b.jpg\n/ü.jpg");
    kui_answer_push(app, 8, KUI_ANSWER_CLOSED, NULL);
    CHECK(answer_is(7, KUI_ANSWER_GIVEN, "/a b.jpg\n/ü.jpg"));
    CHECK(kui_answer_byte(-1) == 0 && kui_answer_byte(1000) == 0);
    CHECK(answer_is(8, KUI_ANSWER_CLOSED, ""));
    CHECK(kui_answer_next() == 0);

    kui_answer_place(app, 9, -33.8688, 151.20929999, 12.34);
    CHECK(answer_is(9, KUI_ANSWER_GIVEN, "-33.86880000 151.20929999 12.3"));
    kui_answer_place(app, 10, -0.5, 0.000000014, -1);
    CHECK(answer_is(10, KUI_ANSWER_GIVEN, "-0.50000000 0.00000001 0.0"));

    int from[] = {1000, 2000, 3000}, seen = 0, last[] = {999, 1999, 2999};
    SDL_Thread *threads[3];
    for (int i = 0; i < 3; i++) threads[i] = SDL_CreateThread(answers, "answers", &from[i]);
    for (int i = 0; i < 3; i++) SDL_WaitThread(threads[i], NULL);
    for (int id; (id = kui_answer_next()) != 0; seen++) {
        int which = id / 1000 - 1;
        CHECK(id == last[which] + 1); /* each thread's own order stays */
        last[which] = id;
    }
    CHECK(seen == 300);
}

static bool notice_is(KuiApp app, int index, int field, const char *expected) {
    int length = kui_notice_length(app, index, field);
    if (length != (int)strlen(expected)) return false;
    for (int i = 0; i < length; i++)
        if (kui_notice_byte(app, index, field, i) != (unsigned char)expected[i]) return false;
    return true;
}

static void test_notices(KuiApp app) {
    CHECK(kui_notice_length(app, 0, 0) == -1);
    CHECK(!kui_native_notify(app, "", "", "", "", 0, 0));
    CHECK(strstr(kui_native_error(app), "no text") != NULL);
    CHECK(kui_native_notify(app, "One", "Body", "note:1", "k", 0, 0));
    CHECK(kui_native_notify(app, NULL, "Two", NULL, NULL, (double)time(NULL) - 5, 0));
    CHECK(notice_is(app, 0, 0, "One") && notice_is(app, 0, 2, "note:1") && notice_is(app, 0, 3, "k") && notice_is(app, 0, 4, "0"));
    CHECK(notice_is(app, 1, 1, "Two") && notice_is(app, 1, 4, "0") && kui_notice_length(app, 1, 3) > 0);
    CHECK(kui_native_notify(app, "Three", "", "", "k", 4102444800.0, 0));
    CHECK(notice_is(app, 1, 0, "Three") && notice_is(app, 1, 4, "4102444800"));
    CHECK(kui_native_notify_cancel(app, "k") && kui_native_notify_cancel(app, "k"));
    CHECK(!kui_native_notify_cancel(app, ""));
    CHECK(kui_notice_length(app, 1, 0) == -1);
    CHECK(kui_notice_length(app, 0, 6) == -1 && kui_notice_length(app, -1, 0) == -1);
}

static struct tm on_clock(double at) {
    time_t moment = (time_t)at;
    struct tm local = {0};
#if defined(_WIN32)
    localtime_s(&local, &moment);
#else
    localtime_r(&moment, &local);
#endif
    return local;
}

#if !defined(_WIN32)
/* The night in which 02:30 is left out moves that message alone, and not the ones after it. */
static void test_left_out_hour(void) {
    const char *zone = getenv("TZ");
    char *before = zone != NULL ? SDL_strdup(zone) : NULL;
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    struct tm first = {.tm_year = 127, .tm_mon = 2, .tm_mday = 26, .tm_hour = 2, .tm_min = 30, .tm_isdst = -1};
    double start = (double)mktime(&first), at = start;
    for (int day = 27; day <= 30; day++) {
        at = kui_notice_next(start, 1, at);
        struct tm local = on_clock(at);
        CHECK(local.tm_mday == day && local.tm_min == 30);
        CHECK(day == 28 || local.tm_hour == 2);
    }
    if (before != NULL) setenv("TZ", before, 1);
    else unsetenv("TZ");
    SDL_free(before);
    tzset();
}
#endif

/* A message that comes back keeps its time of day over the change of the clocks. */
static void test_returning(KuiApp app) {
    double now = (double)time(NULL);
    /* At noon, an hour that no change of the clocks leaves out. */
    struct tm wanted = on_clock(now - 400 * 86400.0);
    wanted.tm_hour = 12;
    wanted.tm_isdst = -1;
    double past = (double)mktime(&wanted);
    for (int days = 1; days <= 7; days += 6) {
        double at = kui_notice_next(past, days, now);
        CHECK(at > now && at <= now + days * 86400.0 + 3600);
        for (int i = 0; i < 400; i++) {
            struct tm local = on_clock(at);
            CHECK(local.tm_hour == wanted.tm_hour && local.tm_min == wanted.tm_min);
            CHECK(days == 1 || local.tm_wday == wanted.tm_wday);
            double next = kui_notice_next(past, days, at);
            CHECK(next > at + days * 86400.0 - 7200 && next < at + days * 86400.0 + 7200);
            at = next;
        }
    }
    /* The first time comes within a week, also when the app gives a later date. */
    CHECK(kui_notice_next(now + 70 * 86400.0, 7, now) <= now + 7 * 86400.0 + 3600);
    CHECK(kui_native_notify(app, "Back", "", "", "back", past, 7));
    int last = 0;
    while (kui_notice_length(app, last + 1, 0) >= 0) last++;
    CHECK(notice_is(app, last, 5, "7") && !notice_is(app, last, 4, "0"));
    CHECK(kui_native_notify_cancel(app, "back"));
    CHECK(!kui_native_notify(app, "Back", "", "", "back", past, 2));
    CHECK(!kui_native_notify(app, "Back", "", "", "back", 0, 1));
}

static bool region_is(KuiApp app, const char *expected) {
    if (kui_region_length(app) != (int)strlen(expected)) return false;
    for (int i = 0; expected[i] != '\0'; i++)
        if (kui_region_byte(app, i) != (unsigned char)expected[i]) return false;
    return kui_region_byte(app, -1) == 0 && kui_region_byte(app, 100) == 0;
}

static void test_region(KuiApp app) {
    char text[24] = "";
    int first = -1, hours = 0;
    CHECK(region_is(app, "US 6 12"));
    kui_region_set(app, "DE 0 24");
    CHECK(region_is(app, "DE 0 24"));
    kui_region_set(app, "");
    CHECK(region_is(app, "US 6 12"));
    CHECK(kui_system_region(text, sizeof(text)));
    /* The region comes first and may be empty. */
    const char *rest = strchr(text, ' ');
    CHECK(rest != NULL && (rest == text || rest == text + 2) && sscanf(rest, "%d %d", &first, &hours) == 2);
    CHECK(first >= 0 && first <= 6 && (hours == 12 || hours == 24));
    printf("region of this system: %s\n", text);
}

static void test_speech(KuiApp app) {
    CHECK(kui_speech_match("ru", "ru-RU") == 1 && kui_speech_match("ru-RU", "ru_ru") == 2 && kui_speech_match("ru", "ru") == 2);
    CHECK(kui_speech_match("en-GB", "en-US") == 1 && kui_speech_match("en", "es-ES") == 0 && kui_speech_match("fi", "fil-PH") == 0);
    CHECK(kui_speech_match("fil", "fi-FI") == 0 && kui_speech_match("", "ru") == 0 && kui_speech_match("ru", "") == 0);
    CHECK(!kui_speech_say(app, "", "ru", 1) && !kui_speech_say(app, "a", "ru", 0) && !kui_speech_say(app, "a", "ru", 11));
    CHECK(kui_speech_say(app, "a", "ru", 0.5) && kui_said_length(app, 0, 0) == 1 && kui_said_byte(app, 0, 0, 0) == 'a');
    CHECK(kui_said_length(app, 1, 0) == -1 && kui_said_length(app, 0, 3) == -1 && kui_said_byte(app, 0, 0, 1) == 0);
    /* The real voices of this computer, without a sound. */
    KuiAppRec *rec = kui_internal_app(app);
    printf("voices here: ru %d, en-GB %d, none for tlh %d\n", kui_system_voice(rec, "ru"), kui_system_voice(rec, "en-GB"), !kui_system_voice(rec, "tlh"));
}

static void test_awake(KuiApp app) {
    CHECK(!kui_kept_awake(app));
    kui_keep_awake(app, true);
    CHECK(kui_kept_awake(app));
    kui_keep_awake(app, false);
    CHECK(!kui_kept_awake(app));
}

static void test_sharing(KuiApp app) {
    CHECK(!kui_share(app, "", ""));
    CHECK(kui_share(app, "x", "/a\n/b"));
    const char *all = "x\n/a\n/b";
    for (int i = 0; all[i] != '\0'; i++) CHECK(kui_shared_byte(app, i) == all[i]);
    CHECK(kui_shared_byte(app, (int)strlen(all)) == 0);
}

static bool same_picture(const char *path, unsigned char expected[4]) {
    SDL_Surface *loaded = SDL_LoadPNG(path);
    Uint8 r = 0, g = 0, b = 0, a = 0;
    bool same = loaded != NULL && loaded->w == 3 && loaded->h == 2 && SDL_ReadSurfacePixel(loaded, 2, 1, &r, &g, &b, &a) &&
                r == expected[0] && g == expected[1] && b == expected[2] && a == expected[3];
    if (!same) fprintf(stderr, "%s: %d %d %d %d\n", path, r, g, b, a);
    SDL_DestroySurface(loaded);
    return same;
}

static void test_pictures(KuiApp app) {
    CHECK(!kui_clipboard_get_image(app, "kui none.png"));
    unsigned char colour[4] = {200, 100, 50, 128};
    SDL_Surface *made = SDL_CreateSurface(3, 2, SDL_PIXELFORMAT_RGBA32);
    CHECK(made != NULL && SDL_WriteSurfacePixel(made, 2, 1, colour[0], colour[1], colour[2], colour[3]));
    CHECK(SDL_SavePNG(made, "kui ü a.png") && kui_clipboard_set_image(app, "kui ü a.png"));
    CHECK(remove("kui ü a.png") == 0 || SDL_RemovePath("kui ü a.png"));
    CHECK(kui_clipboard_get_image(app, "kui b.png") && same_picture("kui b.png", colour));
    /* A bitmap becomes a PNG too. */
    SDL_Surface *opaque = SDL_ConvertSurface(made, SDL_PIXELFORMAT_RGB24);
    colour[3] = 255;
    CHECK(opaque != NULL && SDL_SaveBMP(opaque, "kui c.bmp") && kui_clipboard_set_image(app, "kui c.bmp"));
    CHECK(kui_clipboard_get_image(app, "kui b.png") && same_picture("kui b.png", colour));
    CHECK(!kui_clipboard_set_image(app, "kui nothing.png") && !kui_clipboard_set_image(app, ""));
    CHECK(!kui_clipboard_get_image(app, "no folder/kui b.png"));
    SDL_RemovePath("kui b.png");
    SDL_RemovePath("kui c.bmp");
    SDL_DestroySurface(opaque);
    SDL_DestroySurface(made);
}

static void test_unlock(KuiApp app) {
    KuiAppRec *record = kui_internal_app(app);
    CHECK(kui_unlock(app, "") == 0 && kui_unlock(app, NULL) == 0 && record->native_error[0] != '\0');
    /* Nobody answers, so it stays locked. */
    int id = kui_unlock(app, "Open your diary");
    CHECK(id != 0 && answer_is(id, KUI_ANSWER_CLOSED, ""));
    CHECK(!kui_biometry_request(app, "Open your diary") && kui_biometry_state(app) == KUI_BIOMETRY_UNAVAILABLE);
    /* The older call takes its own answer and leaves the others in line. */
    static const int states[][2] = {{KUI_ANSWER_GIVEN, KUI_BIOMETRY_SUCCESS}, {KUI_ANSWER_CLOSED, KUI_BIOMETRY_FAILED},
                                    {KUI_ANSWER_FAILED, KUI_BIOMETRY_UNAVAILABLE}};
    for (int i = 0; i < 3; i++) {
        record->biometry_question = 50;
        kui_answer_push(app, 51, KUI_ANSWER_GIVEN, "yes");
        CHECK(kui_biometry_state(app) != states[i][1]);
        kui_answer_push(app, 50, states[i][0], "why");
        CHECK(kui_biometry_state(app) == states[i][1] && strcmp(kui_biometry_error(app), "why") == 0);
        CHECK(answer_is(51, KUI_ANSWER_GIVEN, "yes") && kui_answer_next() == 0);
    }
}

#if defined(_WIN32)
/* Asks the real Windows Hello, which a build server does not have. Elsewhere it would show its question. */
static void test_hello(KuiApp app) {
    if (getenv("CI") == NULL) return;
    KuiAppRec *record = kui_internal_app(app);
    if (!kui_system_unlock(record, 90, "Kestrel UI test")) return;
    int id = 0;
    for (int i = 0; i < 300 && (id = kui_answer_next()) == 0; i++) SDL_Delay(100);
    char text[128] = "";
    for (int i = 0; i < kui_answer_length() && i < 127; i++) text[i] = (char)kui_answer_byte(i);
    printf("Windows Hello: state %d, \"%s\"\n", kui_answer_state(), text);
    CHECK(id == 90 && kui_answer_state() == KUI_ANSWER_FAILED && text[0] != '\0');
}

int kui_system_win32_package(const char *text, const char *files);
int kui_system_win32_waiting(const char *key);

static void test_windows(KuiApp app) {
    int package = kui_system_win32_package("words", "");
    printf("share package: %d\n", package);
    CHECK(package == -1 || package == 1);

    kui_instance_claim("org.kestrel.ui.test", "Kestrel UI Test", false);
    KuiAppRec *record = kui_internal_app(app);
    KuiNotice later = {"Tom & \"Ann\"", "<b>\x01 ü 😀\nline", "note:1 2&3", "k", (double)time(NULL) + 3600};
    bool planned = kui_system_notify(record, &later);
    int waiting = kui_system_win32_waiting("k");
    printf("later notification: %d, waiting %d, \"%s\"\n", planned, waiting, record->native_error);
    /* Wine and the smallest editions of Windows show no notifications. */
    if (waiting < 0 || !planned) return;
    CHECK(waiting == 1);
    CHECK(kui_system_notify(record, &later) && kui_system_win32_waiting("k") == 1);
    CHECK(kui_system_win32_waiting("other") == 0);
    CHECK(kui_system_notify_cancel(record, "k") && kui_system_win32_waiting("k") == 0);
    later.at = 0;
    CHECK(kui_system_notify(record, &later) && kui_system_notify_cancel(record, "k"));
}
#endif

int main(void) {
    KuiApp app = kui_app_create("System", 100, 100, KUI_APP_HEADLESS);
    CHECK(app != 0);
    test_answers(app);
    test_notices(app);
#if !defined(_WIN32)
    test_left_out_hour();
#endif
    test_returning(app);
    test_region(app);
    test_awake(app);
    test_speech(app);
    test_sharing(app);
    test_pictures(app);
    test_unlock(app);
#if defined(_WIN32)
    test_hello(app);
    test_windows(app);
#endif
    kui_app_destroy(app);
    return 0;
}
