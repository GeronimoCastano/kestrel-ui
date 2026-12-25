/* The media keys and the media controls of Windows 10 and later: SystemMediaTransportControls. A press arrives on a
 * thread of the system. */
#include "now.h"
#define COBJMACROS
#include "../platform/winrt_win32.h"
#include <systemmediatransportcontrolsinterop.h>
#include <windows.media.h>
#include <windows.storage.streams.h>

typedef __x_ABI_CWindows_CMedia_CISystemMediaTransportControls Controls;
typedef __x_ABI_CWindows_CMedia_CISystemMediaTransportControls2 Controls2;
typedef __x_ABI_CWindows_CMedia_CISystemMediaTransportControlsDisplayUpdater Display;
typedef __x_ABI_CWindows_CMedia_CIMusicDisplayProperties Music;
typedef __x_ABI_CWindows_CMedia_CIMusicDisplayProperties2 Music2;
typedef __x_ABI_CWindows_CMedia_CISystemMediaTransportControlsTimelineProperties Timeline;
typedef __x_ABI_CWindows_CMedia_CISystemMediaTransportControlsButtonPressedEventArgs Pressed;
typedef __x_ABI_CWindows_CMedia_CIPlaybackPositionChangeRequestedEventArgs Moved;
typedef __FITypedEventHandler_2_Windows__CMedia__CSystemMediaTransportControls_Windows__CMedia__CSystemMediaTransportControlsButtonPressedEventArgs OnPress;
typedef __FITypedEventHandler_2_Windows__CMedia__CSystemMediaTransportControls_Windows__CMedia__CSystemMediaTransportControlsButtonPressedEventArgsVtbl OnPressVtbl;
typedef __FITypedEventHandler_2_Windows__CMedia__CSystemMediaTransportControls_Windows__CMedia__CPlaybackPositionChangeRequestedEventArgs OnMove;
typedef __FITypedEventHandler_2_Windows__CMedia__CSystemMediaTransportControls_Windows__CMedia__CPlaybackPositionChangeRequestedEventArgsVtbl OnMoveVtbl;
typedef __x_ABI_CWindows_CStorage_CStreams_CIRandomAccessStream Stream;
typedef __x_ABI_CWindows_CStorage_CStreams_CIRandomAccessStreamReference StreamReference;
typedef __x_ABI_CWindows_CStorage_CStreams_CIRandomAccessStreamReferenceStatics StreamReferences;

/* The headers only declare the ids for C. */
static const IID ID_CONTROLS = {0x99fa3ff4, 0x1742, 0x42a6, {0x90, 0x2e, 0x08, 0x7d, 0x41, 0xf9, 0x65, 0xec}};
static const IID ID_CONTROLS_2 = {0xea98d2f6, 0x7f3c, 0x4af2, {0xa5, 0x86, 0x72, 0x88, 0x98, 0x08, 0xef, 0xb1}};
static const IID ID_INTEROP = {0xddb0472d, 0xc911, 0x4a1f, {0x86, 0xd9, 0xdc, 0x3d, 0x71, 0xa9, 0x5f, 0x5a}};
static const IID ID_MUSIC_2 = {0x00368462, 0x97d3, 0x44b9, {0xb0, 0x0f, 0x00, 0x8a, 0xfc, 0xef, 0xaf, 0x18}};
static const IID ID_ON_MOVE = {0x44e34f15, 0xbdc0, 0x50a7, {0xac, 0xe4, 0x39, 0xe9, 0x1f, 0xb7, 0x53, 0xf1}};
static const IID ID_ON_PRESS = {0x0557e996, 0x7b23, 0x5bae, {0xaa, 0x81, 0xea, 0x0d, 0x67, 0x11, 0x43, 0xa4}};
static const IID ID_STREAM = {0x905a0fe1, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};
static const IID ID_STREAM_REFERENCES = {0x857309dc, 0x3fbf, 0x4e7d, {0x98, 0x6f, 0xef, 0x3b, 0x1a, 0x07, 0xa9, 0x64}};
static const IID ID_TIMELINE = {0x5125316a, 0xc3a2, 0x475b, {0x85, 0x07, 0x93, 0x53, 0x4d, 0xc8, 0x8f, 0x15}};

#define TICKS 1e7 /* a second, in the units of Windows */

/* Both handlers live as long as the program. */
static LONG g_references = 1;

static HRESULT STDMETHODCALLTYPE press_query(OnPress *self, REFIID id, void **out) {
    return kui_winrt_answers(self, id, &ID_ON_PRESS, out, &g_references);
}
static ULONG STDMETHODCALLTYPE press_add(OnPress *self) { (void)self; return (ULONG)InterlockedIncrement(&g_references); }
static ULONG STDMETHODCALLTYPE press_release(OnPress *self) { (void)self; return (ULONG)InterlockedDecrement(&g_references); }
static HRESULT STDMETHODCALLTYPE press_invoke(OnPress *self, Controls *controls, Pressed *pressed) {
    (void)self; (void)controls;
    __x_ABI_CWindows_CMedia_CSystemMediaTransportControlsButton button;
    if (FAILED(pressed->lpVtbl->get_Button(pressed, &button))) return S_OK;
    switch (button) {
    case SystemMediaTransportControlsButton_Play: kui_now_command(KUI_NOW_PLAY, 0.0); break;
    case SystemMediaTransportControlsButton_Pause:
    case SystemMediaTransportControlsButton_Stop: kui_now_command(KUI_NOW_PAUSE, 0.0); break;
    case SystemMediaTransportControlsButton_Next: kui_now_command(KUI_NOW_NEXT, 0.0); break;
    case SystemMediaTransportControlsButton_Previous: kui_now_command(KUI_NOW_PREVIOUS, 0.0); break;
    case SystemMediaTransportControlsButton_FastForward: kui_now_command(KUI_NOW_MOVE, 15.0); break;
    case SystemMediaTransportControlsButton_Rewind: kui_now_command(KUI_NOW_MOVE, -15.0); break;
    default: break;
    }
    return S_OK;
}
static OnPressVtbl g_press_table = {press_query, press_add, press_release, press_invoke};
static OnPress g_press = {&g_press_table};

static HRESULT STDMETHODCALLTYPE move_query(OnMove *self, REFIID id, void **out) {
    return kui_winrt_answers(self, id, &ID_ON_MOVE, out, &g_references);
}
static ULONG STDMETHODCALLTYPE move_add(OnMove *self) { (void)self; return (ULONG)InterlockedIncrement(&g_references); }
static ULONG STDMETHODCALLTYPE move_release(OnMove *self) { (void)self; return (ULONG)InterlockedDecrement(&g_references); }
static HRESULT STDMETHODCALLTYPE move_invoke(OnMove *self, Controls *controls, Moved *moved) {
    (void)self; (void)controls;
    __x_ABI_CWindows_CFoundation_CTimeSpan place;
    if (SUCCEEDED(moved->lpVtbl->get_RequestedPlaybackPosition(moved, &place))) kui_now_command(KUI_NOW_SEEK, (double)place.Duration / TICKS);
    return S_OK;
}
static OnMoveVtbl g_move_table = {move_query, move_add, move_release, move_invoke};
static OnMove g_move = {&g_move_table};

static struct {
    HWND window;
    Controls *controls;
    Controls2 *more;
    Display *display;
    Timeline *timeline;
} g_media;

static void forget(void) {
    if (g_media.timeline != NULL) g_media.timeline->lpVtbl->Release(g_media.timeline);
    if (g_media.display != NULL) g_media.display->lpVtbl->Release(g_media.display);
    if (g_media.more != NULL) g_media.more->lpVtbl->Release(g_media.more);
    if (g_media.controls != NULL) g_media.controls->lpVtbl->Release(g_media.controls);
    memset(&g_media, 0, sizeof(g_media));
}

/* The controls belong to a window, so another window of the app gets its own. */
static bool take(HWND window) {
    if (window == NULL || !kui_winrt_open()) return false;
    if (g_media.window == window) return g_media.controls != NULL;
    forget();
    g_media.window = window;
    kui_winrt.initialize(RO_INIT_SINGLETHREADED);
    ISystemMediaTransportControlsInterop *interop = NULL;
    if (!kui_winrt_factory(L"Windows.Media.SystemMediaTransportControls", &ID_INTEROP, (void **)&interop)) return false;
    HRESULT result = interop->lpVtbl->GetForWindow(interop, window, &ID_CONTROLS, (void **)&g_media.controls);
    interop->lpVtbl->Release(interop);
    if (FAILED(result) || g_media.controls == NULL) { g_media.controls = NULL; return false; }
    Controls *controls = g_media.controls;
    EventRegistrationToken token;
    controls->lpVtbl->add_ButtonPressed(controls, &g_press, &token);
    controls->lpVtbl->get_DisplayUpdater(controls, &g_media.display);
    if (SUCCEEDED(controls->lpVtbl->QueryInterface(controls, &ID_CONTROLS_2, (void **)&g_media.more)) && g_media.more != NULL) {
        g_media.more->lpVtbl->add_PlaybackPositionChangeRequested(g_media.more, &g_move, &token);
        HSTRING type = kui_wide(L"Windows.Media.SystemMediaTransportControlsTimelineProperties");
        IInspectable *made = NULL;
        if (SUCCEEDED(kui_winrt.activate(type, &made)) && made != NULL) {
            made->lpVtbl->QueryInterface(made, &ID_TIMELINE, (void **)&g_media.timeline);
            made->lpVtbl->Release(made);
        }
        kui_winrt.release(type);
    }
    return true;
}

static HSTRING words_of(const char *text) { return kui_hstring(text, strlen(text)); }

static StreamReference *picture(const char *path) {
    static HRESULT(WINAPI *stream_on)(PCWSTR, DWORD, REFIID, void **);
    if (stream_on == NULL) {
        HMODULE library = LoadLibraryW(L"shcore.dll");
        if (library != NULL) stream_on = (void *)GetProcAddress(library, "CreateRandomAccessStreamOnFile");
    }
    wchar_t name[MAX_PATH];
    if (path[0] == '\0' || stream_on == NULL || MultiByteToWideChar(CP_UTF8, 0, path, -1, name, MAX_PATH) <= 0) return NULL;
    for (wchar_t *at = name; *at != L'\0'; at++) if (*at == L'/') *at = L'\\';
    Stream *stream = NULL;
    StreamReferences *make = NULL;
    StreamReference *made = NULL;
    if (FAILED(stream_on(name, 0 /* to read */, &ID_STREAM, (void **)&stream)) || stream == NULL) return NULL;
    if (kui_winrt_factory(L"Windows.Storage.Streams.RandomAccessStreamReference", &ID_STREAM_REFERENCES, (void **)&make)) {
        if (FAILED(make->lpVtbl->CreateFromStream(make, stream, &made))) made = NULL;
        make->lpVtbl->Release(make);
    }
    stream->lpVtbl->Release(stream);
    return made;
}

static void write_words(Display *display, const KuiNowShown *now) {
    Music *music = NULL;
    Music2 *more = NULL;
    display->lpVtbl->ClearAll(display);
    display->lpVtbl->put_Type(display, MediaPlaybackType_Music);
    if (SUCCEEDED(display->lpVtbl->get_MusicProperties(display, &music)) && music != NULL) {
        HSTRING title = words_of(now->title), artist = words_of(now->artist), album = words_of(now->album);
        music->lpVtbl->put_Title(music, title);
        music->lpVtbl->put_Artist(music, artist);
        if (SUCCEEDED(music->lpVtbl->QueryInterface(music, &ID_MUSIC_2, (void **)&more)) && more != NULL) {
            more->lpVtbl->put_AlbumTitle(more, album);
            more->lpVtbl->Release(more);
        }
        kui_winrt.release(title);
        kui_winrt.release(artist);
        kui_winrt.release(album);
        music->lpVtbl->Release(music);
    }
    StreamReference *cover = picture(now->cover);
    if (cover != NULL) {
        display->lpVtbl->put_Thumbnail(display, cover);
        cover->lpVtbl->Release(cover);
    }
    display->lpVtbl->Update(display);
}

void kui_now_system_show(KuiAppRec *app, const KuiNowShown *now, bool words) {
    HWND window = app->window == NULL ? NULL : (HWND)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (!take(window)) return;
    Controls *controls = g_media.controls;
    bool seeks = now->duration > 0.0;
    controls->lpVtbl->put_IsEnabled(controls, TRUE);
    controls->lpVtbl->put_IsPlayEnabled(controls, TRUE);
    controls->lpVtbl->put_IsPauseEnabled(controls, TRUE);
    controls->lpVtbl->put_IsStopEnabled(controls, TRUE);
    controls->lpVtbl->put_IsNextEnabled(controls, (boolean)now->skips);
    controls->lpVtbl->put_IsPreviousEnabled(controls, (boolean)now->skips);
    controls->lpVtbl->put_IsFastForwardEnabled(controls, (boolean)seeks);
    controls->lpVtbl->put_IsRewindEnabled(controls, (boolean)seeks);
    controls->lpVtbl->put_PlaybackStatus(controls, now->playing ? MediaPlaybackStatus_Playing : MediaPlaybackStatus_Paused);
    if (words && g_media.display != NULL) write_words(g_media.display, now);
    if (g_media.more != NULL && g_media.timeline != NULL) {
        __x_ABI_CWindows_CFoundation_CTimeSpan start = {0}, end = {0}, place = {0};
        end.Duration = (INT64)(now->duration * TICKS);
        place.Duration = seeks ? (INT64)(now->position * TICKS) : 0;
        Timeline *timeline = g_media.timeline;
        timeline->lpVtbl->put_StartTime(timeline, start);
        timeline->lpVtbl->put_MinSeekTime(timeline, start);
        timeline->lpVtbl->put_EndTime(timeline, end);
        timeline->lpVtbl->put_MaxSeekTime(timeline, end);
        timeline->lpVtbl->put_Position(timeline, place);
        g_media.more->lpVtbl->UpdateTimelineProperties(g_media.more, timeline);
        g_media.more->lpVtbl->put_PlaybackRate(g_media.more, now->rate > 0.0 ? now->rate : 1.0);
    }
}

void kui_now_system_hide(void) {
    if (g_media.controls == NULL) return;
    if (g_media.display != NULL) {
        g_media.display->lpVtbl->ClearAll(g_media.display);
        g_media.display->lpVtbl->Update(g_media.display);
    }
    g_media.controls->lpVtbl->put_PlaybackStatus(g_media.controls, MediaPlaybackStatus_Closed);
    g_media.controls->lpVtbl->put_IsEnabled(g_media.controls, FALSE);
}

bool kui_now_system_stays(void) { return false; }
