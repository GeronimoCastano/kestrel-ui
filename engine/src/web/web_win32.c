/* The web view on Windows: WebView2, which Windows 11 and an updated Windows 10 bring. Microsoft's loader,
 * WebView2Loader.dll, finds it. An app loads the loader from its own folder with its first page. */
#include "web.h"

#ifdef KUI_WEBVIEW2_FOLDER
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ole2.h> /* WebView2.h needs it first with Microsoft's compiler */
#include <initguid.h>
#include <WebView2.h>
#include <wincodec.h>
#include <math.h>
#include <stdlib.h>

typedef struct WindowsPage {
    int references;
    int id;
    KuiAppRec *app;
    char *sites;
    bool remembers, scripts, closed;
    HWND window, frame; /* the frame cuts the page at its corners and at a scroll container's edge */
    ICoreWebView2Environment *environment;
    ICoreWebView2Controller *controller;
    ICoreWebView2 *view;
    KuiWebNow now;
    bool asked, showing, focused;
    UINT64 navigation; /* the one that `now` tells of */
    wchar_t *next; /* what to load once the view exists: an address, or HTML when `showing` */
    KuiWebPlace last;
    float scale;
    bool placed;
    POINT at;
    IStream *picture; /* WebView2 writes it */
} WindowsPage;

static wchar_t *wide(const char *text) {
    int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    wchar_t *made = calloc((size_t)length + 1, sizeof(wchar_t));
    if (made != NULL) MultiByteToWideChar(CP_UTF8, 0, text, -1, made, length);
    return made;
}

/* Takes a text that WebView2 gave and frees it. */
static void take(char *to, size_t size, LPWSTR from) {
    char *text = from != NULL ? SDL_iconv_string("UTF-8", "UTF-16LE", (const char *)from, (wcslen(from) + 1) * sizeof(wchar_t)) : NULL;
    SDL_strlcpy(to, text != NULL ? text : "", size);
    SDL_free(text);
    CoTaskMemFree(from);
}

static void drop_page(WindowsPage *p) {
    if (--p->references > 0) return;
    free(p->sites);
    free(p->next);
    free(p);
}

/* Every answer and event of WebView2 comes to an object with one method. These objects hold the page, and
 * `run` gets what the method got. */
typedef void (*Run)(WindowsPage *p, HRESULT result, void *sender, void *given);
typedef struct Handler {
    const void *methods;
    int references;
    const IID *kind;
    WindowsPage *page;
    Run run;
} Handler;

static HRESULT STDMETHODCALLTYPE handler_query(Handler *self, REFIID id, void **out) {
    if (!IsEqualIID(id, &IID_IUnknown) && !IsEqualIID(id, self->kind)) { *out = NULL; return E_NOINTERFACE; }
    self->references++;
    *out = self;
    return S_OK;
}
static ULONG STDMETHODCALLTYPE handler_add(Handler *self) { return (ULONG)++self->references; }
static ULONG STDMETHODCALLTYPE handler_release(Handler *self) {
    int left = --self->references;
    if (left == 0) { drop_page(self->page); free(self); }
    return (ULONG)left;
}
static HRESULT STDMETHODCALLTYPE handler_answer(Handler *self, HRESULT result, void *given) {
    self->run(self->page, result, NULL, given);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE handler_done(Handler *self, HRESULT result) {
    self->run(self->page, result, NULL, NULL);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE handler_event(Handler *self, void *sender, void *given) {
    if (!self->page->closed) self->run(self->page, S_OK, sender, given);
    return S_OK;
}
typedef struct { void *query, *add, *release, *invoke; } Methods;
static const Methods g_answer = {handler_query, handler_add, handler_release, handler_answer};
static const Methods g_done = {handler_query, handler_add, handler_release, handler_done};
static const Methods g_event = {handler_query, handler_add, handler_release, handler_event};

/* The caller releases it after WebView2 has taken its own reference. */
static Handler *handler(WindowsPage *p, const Methods *methods, const IID *kind, Run run) {
    Handler *made = calloc(1, sizeof(*made));
    if (made == NULL) return NULL;
    made->methods = methods;
    made->references = 1;
    made->kind = kind;
    made->page = p;
    made->run = run;
    p->references++;
    return made;
}

static void tell(WindowsPage *p) {
    if (p->view != NULL) {
        BOOL can = FALSE;
        LPWSTR text = NULL;
        p->now.back = SUCCEEDED(ICoreWebView2_get_CanGoBack(p->view, &can)) && can;
        p->now.forward = SUCCEEDED(ICoreWebView2_get_CanGoForward(p->view, &can)) && can;
        if (SUCCEEDED(ICoreWebView2_get_Source(p->view, &text))) take(p->now.address, sizeof(p->now.address), text);
        if (SDL_strncmp(p->now.address, "https:", 6) != 0 && SDL_strncmp(p->now.address, "http:", 5) != 0) p->now.address[0] = '\0';
        text = NULL;
        if (SUCCEEDED(ICoreWebView2_get_DocumentTitle(p->view, &text))) take(p->now.title, sizeof(p->now.title), text);
        /* A page without a title gets its address as one, without the scheme. */
        const char *host = SDL_strstr(p->now.address, "://");
        size_t length = strlen(p->now.title);
        if (host != NULL ? SDL_strncmp(host + 3, p->now.title, length) == 0 && (host[3 + length] == '\0' || strcmp(host + 3 + length, "/") == 0)
                         : SDL_strncmp(p->now.title, "about:", 6) == 0 || SDL_strncmp(p->now.title, "data:", 5) == 0) p->now.title[0] = '\0';
    }
    kui_web_tell(p->id, &p->now);
}

static void fail(WindowsPage *p, const char *why) {
    p->now.state = KUI_WEB_FAILED;
    SDL_strlcpy(p->now.problem, why, sizeof(p->now.problem));
    tell(p);
}

static void starting(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)result; (void)sender;
    ICoreWebView2NavigationStartingEventArgs *news = given;
    LPWSTR text = NULL;
    char address[2048] = "";
    BOOL clicked = FALSE, redirected = FALSE;
    if (SUCCEEDED(ICoreWebView2NavigationStartingEventArgs_get_Uri(news, &text))) take(address, sizeof(address), text);
    ICoreWebView2NavigationStartingEventArgs_get_IsUserInitiated(news, &clicked);
    ICoreWebView2NavigationStartingEventArgs_get_IsRedirected(news, &redirected);
    /* HTML from the app comes as an address of its own. */
    bool own = p->showing && SDL_strncmp(address, "data:", 5) == 0, opens = false;
    if (own || kui_web_stays(p->sites, address, &opens)) {
        p->showing = p->showing && own;
        ICoreWebView2NavigationStartingEventArgs_get_NavigationId(news, &p->navigation);
        p->now.state = KUI_WEB_LOADING;
        p->now.problem[0] = '\0';
        tell(p);
        return;
    }
    ICoreWebView2NavigationStartingEventArgs_put_Cancel(news, TRUE);
    /* Only a click opens the browser: a page must not do that by itself. */
    if (opens && clicked && !redirected && !p->asked) { kui_web_leave(address); return; }
    if (!p->asked) return;
    char why[256];
    const char *host = SDL_strstr(address, "://");
    host = host != NULL ? host + 3 : "another address";
    SDL_snprintf(why, sizeof(why), "The page went on to %.*s, which is not among its sites", (int)strcspn(host, "/?#"), host);
    fail(p, why);
}

static void window_wanted(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)result; (void)sender;
    ICoreWebView2NewWindowRequestedEventArgs *news = given;
    LPWSTR text = NULL;
    char address[2048] = "";
    BOOL clicked = FALSE;
    bool opens = false;
    ICoreWebView2NewWindowRequestedEventArgs_put_Handled(news, TRUE);
    ICoreWebView2NewWindowRequestedEventArgs_get_IsUserInitiated(news, &clicked);
    if (SUCCEEDED(ICoreWebView2NewWindowRequestedEventArgs_get_Uri(news, &text))) take(address, sizeof(address), text);
    if (!clicked) return;
    if (kui_web_stays(p->sites, address, &opens)) {
        wchar_t *to = wide(address);
        if (to != NULL) ICoreWebView2_Navigate(p->view, to);
        free(to);
    }
    else if (opens) kui_web_leave(address);
}

static void drawing(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)result; (void)sender; (void)given;
    p->now.drawn = true;
    p->asked = false;
    tell(p);
}

static void changed(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)result; (void)sender; (void)given;
    tell(p);
}

static const char *problem_of(COREWEBVIEW2_WEB_ERROR_STATUS status) {
    switch (status) {
    case COREWEBVIEW2_WEB_ERROR_STATUS_HOST_NAME_NOT_RESOLVED: return "The site was not found";
    case COREWEBVIEW2_WEB_ERROR_STATUS_DISCONNECTED: return "This computer is offline";
    case COREWEBVIEW2_WEB_ERROR_STATUS_TIMEOUT: return "The site did not answer";
    case COREWEBVIEW2_WEB_ERROR_STATUS_CANNOT_CONNECT:
    case COREWEBVIEW2_WEB_ERROR_STATUS_SERVER_UNREACHABLE:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_ABORTED:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_RESET: return "The site could not be reached";
    case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_COMMON_NAME_IS_INCORRECT:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_EXPIRED:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_REVOKED:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_IS_INVALID: return "The site did not prove who it is";
    default: return "The page could not load";
    }
}

static void completed(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)result; (void)sender;
    ICoreWebView2NavigationCompletedEventArgs *news = given;
    BOOL worked = FALSE;
    COREWEBVIEW2_WEB_ERROR_STATUS status = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
    ICoreWebView2NavigationCompletedEventArgs_get_IsSuccess(news, &worked);
    ICoreWebView2NavigationCompletedEventArgs_get_WebErrorStatus(news, &status);
    /* A page that gives way to another one completes too. */
    UINT64 navigation = 0;
    ICoreWebView2NavigationCompletedEventArgs_get_NavigationId(news, &navigation);
    if (p->now.state == KUI_WEB_FAILED || navigation != p->navigation) return;
    /* A site that answers with an error page of its own still shows that. An address that gave no answer at all
     * can have the same unknown status, and only the missing HTTP status tells them apart. */
    int answer = 0;
    ICoreWebView2NavigationCompletedEventArgs2 *newer = NULL;
    if (SUCCEEDED(ICoreWebView2NavigationCompletedEventArgs_QueryInterface(news, &IID_ICoreWebView2NavigationCompletedEventArgs2, (void **)&newer))) {
        ICoreWebView2NavigationCompletedEventArgs2_get_HttpStatusCode(newer, &answer);
        ICoreWebView2NavigationCompletedEventArgs2_Release(newer);
    }
    /* A download leaves the page as it was. */
    if (worked || answer != 0 || status == COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED) {
        p->now.state = KUI_WEB_READY;
        tell(p);
    } else {
        fail(p, problem_of(status));
    }
}

static void broke(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)result; (void)sender;
    COREWEBVIEW2_PROCESS_FAILED_KIND kind = COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED;
    ICoreWebView2ProcessFailedEventArgs_get_ProcessFailedKind((ICoreWebView2ProcessFailedEventArgs *)given, &kind);
    if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED || kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED)
        fail(p, "The page stopped working");
}

/* The app has no way to ask on behalf of a page, so a page gets neither camera nor microphone nor location. */
static void permission(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)p; (void)result; (void)sender;
    ICoreWebView2PermissionRequestedEventArgs_put_State((ICoreWebView2PermissionRequestedEventArgs *)given, COREWEBVIEW2_PERMISSION_STATE_DENY);
}

/* A file to download is for the person's browser, which has a place for it. */
static void download(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)p; (void)result; (void)sender;
    ICoreWebView2DownloadStartingEventArgs *news = given;
    ICoreWebView2DownloadOperation *operation = NULL;
    ICoreWebView2DownloadStartingEventArgs_put_Cancel(news, TRUE);
    if (FAILED(ICoreWebView2DownloadStartingEventArgs_get_DownloadOperation(news, &operation)) || operation == NULL) return;
    LPWSTR text = NULL;
    char address[2048] = "";
    if (SUCCEEDED(ICoreWebView2DownloadOperation_get_Uri(operation, &text))) take(address, sizeof(address), text);
    ICoreWebView2DownloadOperation_Release(operation);
    if (SDL_strncmp(address, "https://", 8) == 0) kui_web_leave(address);
}

static void got_focus(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)result; (void)sender; (void)given;
    p->focused = true;
}
static void lost_focus(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)result; (void)sender; (void)given;
    p->focused = false;
}

static void load_next(WindowsPage *p) {
    if (p->next == NULL || p->view == NULL) return;
    p->asked = true;
    HRESULT result = p->showing ? ICoreWebView2_NavigateToString(p->view, p->next) : ICoreWebView2_Navigate(p->view, p->next);
    free(p->next);
    p->next = NULL;
    if (FAILED(result)) fail(p, p->showing ? "The text is too long to show" : "The address is not valid");
}

static void settle(WindowsPage *p) {
    ICoreWebView2Settings *settings = NULL;
    if (FAILED(ICoreWebView2_get_Settings(p->view, &settings))) return;
    ICoreWebView2Settings_put_IsScriptEnabled(settings, p->scripts);
    ICoreWebView2Settings_put_IsWebMessageEnabled(settings, FALSE);
    ICoreWebView2Settings_put_AreHostObjectsAllowed(settings, FALSE);
    ICoreWebView2Settings_put_AreDevToolsEnabled(settings, FALSE);
    ICoreWebView2Settings_put_IsStatusBarEnabled(settings, FALSE);
    /* The keys of a browser, such as F5 and Ctrl+P. Copy and paste stay. */
    ICoreWebView2Settings3 *keys = NULL;
    if (SUCCEEDED(ICoreWebView2Settings_QueryInterface(settings, &IID_ICoreWebView2Settings3, (void **)&keys))) {
        ICoreWebView2Settings3_put_AreBrowserAcceleratorKeysEnabled(keys, FALSE);
        ICoreWebView2Settings3_Release(keys);
    }
    ICoreWebView2Settings_Release(settings);
}

static void listen(WindowsPage *p) {
    EventRegistrationToken token;
    Handler *made;
#define ON(object, type, event, kind, run) \
    if ((made = handler(p, &g_event, &IID_ICoreWebView2##kind##EventHandler, run)) != NULL) { \
        type##_add_##event(object, (ICoreWebView2##kind##EventHandler *)made, &token); \
        handler_release(made); \
    }
    ON(p->view, ICoreWebView2, NavigationStarting, NavigationStarting, starting)
    ON(p->view, ICoreWebView2, NewWindowRequested, NewWindowRequested, window_wanted)
    ON(p->view, ICoreWebView2, ContentLoading, ContentLoading, drawing)
    ON(p->view, ICoreWebView2, NavigationCompleted, NavigationCompleted, completed)
    ON(p->view, ICoreWebView2, SourceChanged, SourceChanged, changed)
    ON(p->view, ICoreWebView2, HistoryChanged, HistoryChanged, changed)
    ON(p->view, ICoreWebView2, DocumentTitleChanged, DocumentTitleChanged, changed)
    ON(p->view, ICoreWebView2, ProcessFailed, ProcessFailed, broke)
    ON(p->view, ICoreWebView2, PermissionRequested, PermissionRequested, permission)
    ON(p->controller, ICoreWebView2Controller, GotFocus, FocusChanged, got_focus)
    ON(p->controller, ICoreWebView2Controller, LostFocus, FocusChanged, lost_focus)
    ICoreWebView2_4 *newer = NULL;
    if (SUCCEEDED(ICoreWebView2_QueryInterface(p->view, &IID_ICoreWebView2_4, (void **)&newer))) {
        ON(newer, ICoreWebView2_4, DownloadStarting, DownloadStarting, download)
        ICoreWebView2_4_Release(newer);
    }
#undef ON
}

static void controller_made(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)sender;
    ICoreWebView2Controller *controller = given;
    if (p->closed) { if (controller != NULL) ICoreWebView2Controller_Close(controller); return; }
    if (FAILED(result) || controller == NULL || FAILED(ICoreWebView2Controller_get_CoreWebView2(controller, &p->view))) {
        fail(p, "WebView2 could not start");
        return;
    }
    ICoreWebView2Controller_AddRef(controller);
    p->controller = controller;
    p->placed = false;
    settle(p);
    listen(p);
    load_next(p);
    /* The next frame puts it in its place. */
    kui_wake(p->app->handle);
}

static void environment_made(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)sender;
    if (p->closed) return;
    if (FAILED(result) || given == NULL) { fail(p, "WebView2 could not start"); return; }
    p->environment = given;
    ICoreWebView2Environment_AddRef(p->environment);
    Handler *made = handler(p, &g_answer, &IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, controller_made);
    if (made == NULL) return;
    ICoreWebView2CreateCoreWebView2ControllerCompletedHandler *answer = (void *)made;
    ICoreWebView2Environment10 *newer = NULL;
    ICoreWebView2ControllerOptions *options = NULL;
    HRESULT asked = E_FAIL;
    if (p->remembers) {
        asked = ICoreWebView2Environment_CreateCoreWebView2Controller(p->environment, p->frame, answer);
    } else if (SUCCEEDED(ICoreWebView2Environment_QueryInterface(p->environment, &IID_ICoreWebView2Environment10, (void **)&newer))) {
        /* A private page keeps nothing on the disk. */
        if (SUCCEEDED(ICoreWebView2Environment10_CreateCoreWebView2ControllerOptions(newer, &options))) {
            if (SUCCEEDED(ICoreWebView2ControllerOptions_put_IsInPrivateModeEnabled(options, TRUE)))
                asked = ICoreWebView2Environment10_CreateCoreWebView2ControllerWithOptions(newer, p->frame, options, answer);
            ICoreWebView2ControllerOptions_Release(options);
        }
        ICoreWebView2Environment10_Release(newer);
    }
    handler_release(made);
    if (FAILED(asked)) fail(p, "Update the WebView2 Runtime to show this page here");
}

typedef HRESULT(STDAPICALLTYPE *Create)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions *, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *);
typedef HRESULT(STDAPICALLTYPE *Version)(PCWSTR, LPWSTR *);

static Create loader(void) {
    static bool tried;
    static Create create;
    if (tried) return create;
    tried = true;
    /* From the folder of the app alone, so no other folder can slip in a library of the same name. */
    HMODULE library = LoadLibraryExW(L"WebView2Loader.dll", NULL, LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
    if (library == NULL) library = LoadLibraryExA(KUI_WEBVIEW2_FOLDER "/WebView2Loader.dll", NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
    if (library == NULL) return NULL;
    Version version = (Version)(void *)GetProcAddress(library, "GetAvailableCoreWebView2BrowserVersionString");
    LPWSTR found = NULL;
    if (version == NULL || FAILED(version(NULL, &found)) || found == NULL) return NULL;
    CoTaskMemFree(found);
    return create = (Create)(void *)GetProcAddress(library, "CreateCoreWebView2EnvironmentWithOptions");
}

static HWND make_frame(HWND parent) {
    static ATOM type;
    HINSTANCE module = GetModuleHandleW(NULL);
    if (type == 0) {
        WNDCLASSW kind = {.lpfnWndProc = DefWindowProcW, .hInstance = module, .lpszClassName = L"KestrelWebFrame"};
        type = RegisterClassW(&kind);
    }
    return CreateWindowExW(0, L"KestrelWebFrame", L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 1, 1, parent, NULL, module, NULL);
}

void *kui_web_system_open(KuiAppRec *app, const KuiWebStart *start, char *problem, size_t size) {
    HWND window = app->window != NULL ? (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(app->window),
                                                                     SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL) : NULL;
    if (window == NULL) { SDL_strlcpy(problem, "A page needs a window", size); return NULL; }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Create create = loader();
    if (create == NULL) { SDL_strlcpy(problem, "Install the WebView2 Runtime from Microsoft to show this page here", size); return NULL; }
    WindowsPage *p = calloc(1, sizeof(*p));
    if (p == NULL) return NULL;
    p->references = 1;
    p->id = start->id;
    p->app = app;
    p->sites = _strdup(start->sites);
    p->remembers = start->remembers;
    p->scripts = start->scripts;
    p->now.state = KUI_WEB_LOADING;
    p->window = window;
    p->frame = make_frame(window);
    char name[256], *folder = NULL;
    if (program_name(name, sizeof(name))) folder = SDL_GetPrefPath("KestrelUI", name);
    wchar_t *path = folder != NULL ? wide(folder) : NULL;
    SDL_free(folder);
    Handler *made = handler(p, &g_answer, &IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, environment_made);
    HRESULT result = p->sites == NULL || p->frame == NULL || path == NULL || made == NULL ? E_FAIL
                   : create(NULL, path, NULL, (ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *)made);
    free(path);
    if (made != NULL) handler_release(made);
    if (SUCCEEDED(result)) return p;
    SDL_strlcpy(problem, "WebView2 could not start", size);
    kui_web_system_close(p);
    return NULL;
}

void kui_web_system_close(void *web) {
    WindowsPage *p = web;
    p->closed = true;
    if (p->focused) SetFocus(p->window);
    if (p->controller != NULL) { ICoreWebView2Controller_Close(p->controller); ICoreWebView2Controller_Release(p->controller); }
    if (p->view != NULL) ICoreWebView2_Release(p->view);
    if (p->environment != NULL) ICoreWebView2Environment_Release(p->environment);
    p->controller = NULL;
    p->view = NULL;
    p->environment = NULL;
    if (p->picture != NULL) IStream_Release(p->picture);
    p->picture = NULL;
    if (p->frame != NULL) DestroyWindow(p->frame);
    drop_page(p);
}

static void load(WindowsPage *p, const char *what, bool html) {
    kui_web_begins(&p->now);
    p->navigation = 0;
    free(p->next);
    p->next = wide(what);
    p->showing = html;
    load_next(p);
}

void kui_web_system_go(void *web, const char *address) { load(web, address, false); }
void kui_web_system_show(void *web, const char *html) { load(web, html, true); }

void kui_web_system_move(void *web, int step) {
    WindowsPage *p = web;
    if (p->view == NULL) return;
    if (step < 0) ICoreWebView2_GoBack(p->view);
    else if (step > 0) ICoreWebView2_GoForward(p->view);
    else ICoreWebView2_Reload(p->view);
}

void kui_web_system_place(void *web, const KuiWebPlace *place) {
    WindowsPage *p = web;
    if (p->controller == NULL) return;
    POINT at = {0, 0};
    ClientToScreen(p->window, &at);
    /* The lists and menus of a page are windows of their own, which need to know where the page went. */
    if (at.x != p->at.x || at.y != p->at.y) { p->at = at; ICoreWebView2Controller_NotifyParentWindowPositionChanged(p->controller); }
    int wide_now = 0;
    SDL_GetWindowSizeInPixels(p->app->window, &wide_now, NULL);
    float scale = p->app->width > 0 ? (float)wide_now / (float)p->app->width : 1.0f;
    if (p->placed && scale == p->scale && memcmp(place, &p->last, sizeof(*place)) == 0) return;
    p->last = *place;
    p->scale = scale;
    p->placed = true;
    if (place->shown) {
        LONG x = lroundf(place->part[0] * scale), y = lroundf(place->part[1] * scale);
        LONG width = lroundf((place->part[0] + place->part[2]) * scale) - x, height = lroundf((place->part[1] + place->part[3]) * scale) - y;
        RECT box = {lroundf(place->box[0] * scale) - x, lroundf(place->box[1] * scale) - y,
                    lroundf((place->box[0] + place->box[2]) * scale) - x, lroundf((place->box[1] + place->box[3]) * scale) - y};
        SetWindowPos(p->frame, HWND_TOP, x, y, width, height, SWP_NOACTIVATE);
        /* A page cut by a scroll container keeps square corners there. The window owns the region. */
        int round = box.left == 0 && box.top == 0 && box.right == width && box.bottom == height ? (int)lroundf(place->radius * scale * 2.0f) : 0;
        SetWindowRgn(p->frame, round > 0 ? CreateRoundRectRgn(0, 0, width + 1, height + 1, round, round) : NULL, TRUE);
        ICoreWebView2Controller_put_Bounds(p->controller, box);
    } else if (p->focused) {
        SetFocus(p->window);
    }
    ICoreWebView2Controller_put_IsVisible(p->controller, place->shown);
    ShowWindow(p->frame, place->shown ? SW_SHOWNA : SW_HIDE);
}

/* WebView2 gives a PNG. */
static void give_picture(int id, IStream *stream) {
    IWICImagingFactory *factory = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICBitmapSource *picture = NULL;
    UINT width = 0, height = 0;
    LARGE_INTEGER start = {0};
    IStream_Seek(stream, start, STREAM_SEEK_SET, NULL);
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&factory)) &&
        SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(factory, stream, NULL, WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame)) &&
        SUCCEEDED(WICConvertBitmapSource(&GUID_WICPixelFormat32bppPBGRA, (IWICBitmapSource *)frame, &picture)) &&
        SUCCEEDED(IWICBitmapSource_GetSize(picture, &width, &height)) && width > 0 && height > 0) {
        unsigned char *pixels = malloc((size_t)width * height * 4);
        if (pixels != NULL && SUCCEEDED(IWICBitmapSource_CopyPixels(picture, NULL, width * 4, width * height * 4, pixels)))
            kui_web_shot(id, (int)width, (int)height, (size_t)width * 4, true, pixels);
        free(pixels);
    }
    if (picture != NULL) IWICBitmapSource_Release(picture);
    if (frame != NULL) IWICBitmapFrameDecode_Release(frame);
    if (decoder != NULL) IWICBitmapDecoder_Release(decoder);
    if (factory != NULL) IWICImagingFactory_Release(factory);
}

static void picture_made(WindowsPage *p, HRESULT result, void *sender, void *given) {
    (void)sender; (void)given;
    if (SUCCEEDED(result) && !p->closed && p->picture != NULL) give_picture(p->id, p->picture);
}

void kui_web_system_shoot(void *web) {
    WindowsPage *p = web;
    if (p->view == NULL) return;
    if (p->picture != NULL) IStream_Release(p->picture);
    p->picture = NULL;
    Handler *made = handler(p, &g_done, &IID_ICoreWebView2CapturePreviewCompletedHandler, picture_made);
    if (made == NULL) return;
    if (SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &p->picture)))
        ICoreWebView2_CapturePreview(p->view, COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, p->picture,
                                     (ICoreWebView2CapturePreviewCompletedHandler *)made);
    handler_release(made);
}

bool kui_web_system_focused(void *web) { return ((WindowsPage *)web)->focused; }
void kui_web_system_blur(void *web) { WindowsPage *p = web; if (p->focused) SetFocus(p->window); }
#else
/* This build had no WebView2 header. */
void *kui_web_system_open(KuiAppRec *app, const KuiWebStart *start, char *problem, size_t size) {
    (void)app; (void)start;
    SDL_strlcpy(problem, "This app was built without a web view", size);
    return NULL;
}
void kui_web_system_close(void *web) { (void)web; }
void kui_web_system_go(void *web, const char *address) { (void)web; (void)address; }
void kui_web_system_show(void *web, const char *html) { (void)web; (void)html; }
void kui_web_system_move(void *web, int step) { (void)web; (void)step; }
void kui_web_system_place(void *web, const KuiWebPlace *place) { (void)web; (void)place; }
void kui_web_system_shoot(void *web) { (void)web; }
bool kui_web_system_focused(void *web) { (void)web; return false; }
void kui_web_system_blur(void *web) { (void)web; }
#endif
