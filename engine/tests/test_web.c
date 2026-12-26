/* Shows real pages with the web view of this system, in a window: a title that a script wrote, a page without
 * scripts, an address that nobody answers, the sites rule and the picture that a dialog lies on. */
#include "../src/web/web.h"

#include <stdio.h>
#include <string.h>

enum { NEWS = 7, SKIPPED = 77 };

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static KuiApp g_app;
static int g_page;
static bool g_dialog;

static void build(void) {
    char name[32];
    kui_frame_begin(g_app);
    KuiNode root = kui_node(g_app, KUI_BOX, 0, "root");
    KuiNode box = kui_node(g_app, KUI_BOX, root, "web");
    kui_node_f32(g_app, box, KUI_PROP_WIDTH, 300.0);
    kui_node_f32(g_app, box, KUI_PROP_HEIGHT, 200.0);
    KuiNode picture = kui_node(g_app, KUI_IMAGE, box, "picture");
    snprintf(name, sizeof(name), "web:%d", g_page);
    kui_node_image(g_app, picture, name, 1);
    kui_node_f32(g_app, picture, KUI_PROP_WIDTH, 300.0);
    kui_node_f32(g_app, picture, KUI_PROP_HEIGHT, 200.0);
    if (g_dialog) {
        KuiNode over = kui_node(g_app, KUI_BOX, root, "dialog");
        kui_node_i32(g_app, over, KUI_PROP_POSITION, 1);
        kui_node_f32(g_app, over, KUI_PROP_LEFT, 60.0);
        kui_node_f32(g_app, over, KUI_PROP_TOP, 40.0);
        kui_node_f32(g_app, over, KUI_PROP_WIDTH, 120.0);
        kui_node_f32(g_app, over, KUI_PROP_HEIGHT, 80.0);
    }
    kui_frame_end(g_app);
}

static const char *text(int what) {
    static char out[2100];
    int length = kui_web_text_length(g_page, what);
    for (int i = 0; i < length; i++) out[i] = (char)kui_web_text_byte(g_page, what, i);
    out[length] = '\0';
    return out;
}

static void report(void) {
    fprintf(stderr, "state %d, address '%s', ", kui_web_state(g_page), text(KUI_WEB_ADDRESS));
    fprintf(stderr, "title '%s', ", text(KUI_WEB_TITLE));
    fprintf(stderr, "problem '%s'\n", text(KUI_WEB_PROBLEM));
}

static bool finished(void) { return kui_web_state(g_page) != KUI_WEB_LOADING; }
static const char *g_title;
static bool titled(void) { return kui_web_state(g_page) == KUI_WEB_READY && strcmp(text(KUI_WEB_TITLE), g_title) == 0; }
static bool pictured(void) {
    int width = 0, height = 0;
    char name[32];
    snprintf(name, sizeof(name), "web:%d", g_page);
    return kui_web_image(kui_internal_app(g_app), name, &width, &height) != NULL && width >= 300 && height >= 200;
}

/* Runs the app until something holds, for at most 30 seconds. */
static bool until(bool (*holds)(void)) {
    Uint64 limit = SDL_GetTicks() + 30000;
    while (SDL_GetTicks() < limit) {
        kui_event_poll(g_app, 10.0);
        build();
        if (holds()) return true;
    }
    report();
    return false;
}

static bool stays(const char *sites, const char *address, bool browser) {
    bool opens = false, stay = kui_web_stays(sites, address, &opens);
    return stay || (browser && opens);
}

static void sites(void) {
    bool opens;
    CHECK(kui_web_stays("example.com", "https://example.com/a", &opens));
    CHECK(kui_web_stays("other.org\nexample.com", "https://EN.example.com:8443?q", &opens));
    CHECK(kui_web_stays("*", "https://anything.net", &opens));
    CHECK(kui_web_stays("localhost", "http://localhost:80/", &opens));
    CHECK(kui_web_stays("", "about:blank", &opens));
    /* These go to the person's browser. */
    CHECK(!stays("example.com", "https://badexample.com", false) && stays("example.com", "https://badexample.com", true));
    CHECK(!stays("example.com", "http://example.com", false) && stays("example.com", "http://example.com", true));
    CHECK(!stays("example.com", "https://example.com@evil.net/", false));
    CHECK(!stays("example.com", "https://evil.net\\@example.com/", false));
    CHECK(!stays("example.com", "https://evil.net/#https://example.com", false));
    CHECK(!stays("example.com", "mailto:a@example.com", false) && stays("example.com", "mailto:a@example.com", true));
    /* And these nowhere. */
    CHECK(!stays("*", "file:///etc/passwd", true));
    CHECK(!stays("*", "javascript:alert(1)", true));
    CHECK(!stays("*", "data:text/html,x", true));
    CHECK(!stays("*", "https:///", true));
}

int main(void) {
    sites();
    g_app = kui_app_create("Web test", 360, 240, 0);
    if (g_app == 0) { fprintf(stderr, "no window\n"); return 1; }
    build();
    g_page = kui_web_open(g_app, "web", "127.0.0.1", false, true, NEWS);
    CHECK(g_page == 1);
    if (kui_web_state(g_page) == KUI_WEB_FAILED) {
        printf("no web view here: %s\n", text(KUI_WEB_PROBLEM));
        return strstr(text(KUI_WEB_PROBLEM), "Install") != NULL ? SKIPPED : 1;
    }
    SDL_Event back = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_AC_BACK}};
    CHECK(!kui_web_takes(kui_internal_app(g_app), &back));
    kui_web_show(g_page, "<html><body style='background:#208040'><script>document.title = 'Sum ' + (40 + 2)</script></body></html>");
    CHECK((g_title = "Sum 42", until(titled)));
    CHECK(kui_web_state(g_page) == KUI_WEB_READY && text(KUI_WEB_ADDRESS)[0] == '\0');
    CHECK(!kui_web_can_move(g_page, -1) && !kui_web_can_move(g_page, 1));
#if !defined(__APPLE__) /* WebKit draws no picture in a window that lies behind others */
    for (int i = 0; i < 20; i++) { kui_event_poll(g_app, 10.0); build(); }
    g_dialog = true;
    CHECK(until(pictured));
    g_dialog = false;
#endif

    /* Nobody answers at this port. */
    kui_web_go(g_page, "http://127.0.0.1:47193/");
    bool ended = until(finished);
    CHECK(ended && kui_web_state(g_page) == KUI_WEB_FAILED && text(KUI_WEB_PROBLEM)[0] != '\0');
    if (failures > 0) report();
    kui_web_go(g_page, "http://example.com/");
    CHECK(kui_web_state(g_page) == KUI_WEB_FAILED && strstr(text(KUI_WEB_PROBLEM), "https") != NULL);
    /* A page that failed can be used again. */
    kui_web_show(g_page, "<title>Again</title>");
    CHECK((g_title = "Again", until(titled)));
    kui_web_close(g_page);

    g_page = kui_web_open(g_app, "web", "", false, false, NEWS);
    kui_web_show(g_page, "<title>Still</title><script>document.title = 'Moved'</script>");
    CHECK((g_title = "Still", until(titled)));
    kui_web_close(g_page);
    build();
    kui_app_destroy(g_app);
    if (failures == 0) puts("web tests passed");
    return failures != 0;
}
