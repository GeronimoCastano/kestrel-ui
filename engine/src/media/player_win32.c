/* Video and sound on Windows, through the Media Engine of Media Foundation. The library is opened at run time,
 * because an N edition of Windows has none and would not start an app that links it. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include "../internal.h"
#include "player.h"

#include <windows.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfmediaengine.h>
#include <wincodec.h>
#include <math.h>
#include <stdlib.h>

/* Values of dxgiformat.h and mfmediaengine.h. */
#define FORMAT_BGRA 87

typedef struct WindowsPlayer {
    IMFMediaEngineNotify notify; /* first, so its pointer is the player's */
    LONG references;
    IMFMediaEngine *engine;
    IWICImagingFactory *pictures;
    IWICBitmap *bitmap;
    IWICBitmapLock *lock;
    int bitmap_w, bitmap_h;
    bool playing, fresh;
    LONG failed; /* the engine's error, plus one */
    LONG redraw; /* the first picture came or a seek ended, so the picture of a paused film changed */
} WindowsPlayer;

static HRESULT STDMETHODCALLTYPE query(IMFMediaEngineNotify *self, REFIID id, void **out) {
    if (!IsEqualIID(id, &IID_IUnknown) && !IsEqualIID(id, &IID_IMFMediaEngineNotify)) { *out = NULL; return E_NOINTERFACE; }
    *out = self;
    InterlockedIncrement(&((WindowsPlayer *)self)->references);
    return S_OK;
}
static ULONG STDMETHODCALLTYPE add(IMFMediaEngineNotify *self) { return (ULONG)InterlockedIncrement(&((WindowsPlayer *)self)->references); }
static ULONG STDMETHODCALLTYPE release(IMFMediaEngineNotify *self) {
    LONG left = InterlockedDecrement(&((WindowsPlayer *)self)->references);
    if (left == 0) free(self);
    return (ULONG)left;
}
/* On a thread of Media Foundation. */
static HRESULT STDMETHODCALLTYPE happened(IMFMediaEngineNotify *self, DWORD event, DWORD_PTR first, DWORD second) {
    WindowsPlayer *p = (WindowsPlayer *)self;
    (void)second;
    if (event == MF_MEDIA_ENGINE_EVENT_ERROR) InterlockedExchange(&p->failed, (LONG)first + 1);
    if (event == MF_MEDIA_ENGINE_EVENT_SEEKED || event == MF_MEDIA_ENGINE_EVENT_FIRSTFRAMEREADY) InterlockedExchange(&p->redraw, 1);
    if (event != MF_MEDIA_ENGINE_EVENT_TIMEUPDATE) kui_player_woke();
    return S_OK;
}
static IMFMediaEngineNotifyVtbl g_notify = {query, add, release, happened};

typedef HRESULT(WINAPI *Start)(ULONG, DWORD);
typedef HRESULT(WINAPI *Attributes)(IMFAttributes **, UINT32);

static Attributes media_library(void) {
    static bool tried;
    static Attributes attributes;
    if (tried) return attributes;
    tried = true;
    HMODULE library = LoadLibraryExW(L"mfplat.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    Start start = library != NULL ? (Start)(void (*)(void))GetProcAddress(library, "MFStartup") : NULL;
    if (start != NULL && SUCCEEDED(start(MF_VERSION, MFSTARTUP_FULL)))
        attributes = (Attributes)(void (*)(void))GetProcAddress(library, "MFCreateAttributes");
    return attributes;
}

void *kui_player_system_open(const char *address, bool file, char *problem, size_t size) {
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Attributes attributes = media_library();
    WindowsPlayer *p = calloc(1, sizeof(*p));
    IMFMediaEngineClassFactory *factory = NULL;
    IMFAttributes *settings = NULL;
    BSTR url = NULL;
    /* The engine takes a plain path too, with the slashes of Windows. */
    wchar_t *wide = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", address, strlen(address) + 1);
    bool ok = p != NULL && attributes != NULL && wide != NULL && (SUCCEEDED(com) || com == RPC_E_CHANGED_MODE);
    if (file && wide != NULL) for (wchar_t *at = wide; *at != L'\0'; at++) if (*at == L'/') *at = L'\\';
    if (p != NULL) { p->notify.lpVtbl = &g_notify; p->references = 1; }
    ok = ok && SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&p->pictures));
    ok = ok && SUCCEEDED(CoCreateInstance(&CLSID_MFMediaEngineClassFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IMFMediaEngineClassFactory, (void **)&factory));
    ok = ok && SUCCEEDED(attributes(&settings, 2));
    ok = ok && SUCCEEDED(IMFAttributes_SetUnknown(settings, &MF_MEDIA_ENGINE_CALLBACK, (IUnknown *)&p->notify));
    ok = ok && SUCCEEDED(IMFAttributes_SetUINT32(settings, &MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, FORMAT_BGRA));
    ok = ok && SUCCEEDED(IMFMediaEngineClassFactory_CreateInstance(factory, 0, settings, &p->engine));
    ok = ok && (url = SysAllocString(wide)) != NULL;
    ok = ok && SUCCEEDED(IMFMediaEngine_SetPreload(p->engine, MF_MEDIA_ENGINE_PRELOAD_AUTOMATIC));
    ok = ok && SUCCEEDED(IMFMediaEngine_SetSource(p->engine, url));
    SysFreeString(url);
    SDL_free(wide);
    if (settings != NULL) IMFAttributes_Release(settings);
    if (factory != NULL) IMFMediaEngineClassFactory_Release(factory);
    if (ok) return p;
    SDL_strlcpy(problem, "Install the Media Feature Pack for Windows to play this", size);
    if (p != NULL) kui_player_system_close(p);
    return NULL;
}

void kui_player_system_close(void *player) {
    WindowsPlayer *p = player;
    kui_player_system_done(p);
    if (p->engine != NULL) { IMFMediaEngine_Shutdown(p->engine); IMFMediaEngine_Release(p->engine); }
    if (p->bitmap != NULL) IWICBitmap_Release(p->bitmap);
    if (p->pictures != NULL) IWICImagingFactory_Release(p->pictures);
    p->engine = NULL;
    release(&p->notify);
}

void kui_player_system_play(void *player, bool playing) {
    WindowsPlayer *p = player;
    p->playing = playing;
    if (playing) IMFMediaEngine_Play(p->engine);
    else IMFMediaEngine_Pause(p->engine);
}

void kui_player_system_seek(void *player, double seconds) { IMFMediaEngine_SetCurrentTime(((WindowsPlayer *)player)->engine, seconds); }
void kui_player_system_volume(void *player, double volume) { IMFMediaEngine_SetVolume(((WindowsPlayer *)player)->engine, volume); }
void kui_player_system_rate(void *player, double rate) {
    IMFMediaEngine_SetDefaultPlaybackRate(((WindowsPlayer *)player)->engine, rate);
    IMFMediaEngine_SetPlaybackRate(((WindowsPlayer *)player)->engine, rate);
}

/* The engine moves on to the next picture only when it is asked for one. A film that nobody asks finishes no
 * seek and has no end, so this runs for a film off the screen too. */
static void look_for_picture(WindowsPlayer *p) {
    LONGLONG at;
    if (!IMFMediaEngine_HasVideo(p->engine)) return;
    if (IMFMediaEngine_OnVideoStreamTick(p->engine, &at) == S_OK) p->fresh = true;
    if (InterlockedExchange(&p->redraw, 0) != 0) p->fresh = true;
}

static double number(double value) { return isfinite(value) && value > 0.0 ? value : 0.0; }

void kui_player_system_now(void *player, KuiPlayerNow *now) {
    WindowsPlayer *p = player;
    LONG failed = InterlockedCompareExchange(&p->failed, 0, 0);
    if (failed != 0) {
        static const char *const why[] = {"The system cannot play this", "The film was stopped", "The film could not be loaded",
                                          "The film is damaged", "The system cannot play this kind of file"};
        now->state = KUI_PLAYER_FAILED;
        SDL_strlcpy(now->problem, why[failed - 1 < (LONG)SDL_arraysize(why) ? failed - 1 : 0], sizeof(now->problem));
        return;
    }
    USHORT stage = IMFMediaEngine_GetReadyState(p->engine);
    now->seeking = IMFMediaEngine_IsSeeking(p->engine);
    if (stage < MF_MEDIA_ENGINE_READY_HAVE_METADATA) { now->state = KUI_PLAYER_LOADING; return; }
    look_for_picture(p);
    now->position = number(IMFMediaEngine_GetCurrentTime(p->engine));
    now->duration = number(IMFMediaEngine_GetDuration(p->engine));
    IMFMediaTimeRange *loaded = NULL;
    if (SUCCEEDED(IMFMediaEngine_GetBuffered(p->engine, &loaded)) && loaded != NULL) {
        DWORD parts = IMFMediaTimeRange_GetLength(loaded);
        double end = 0.0;
        if (parts > 0 && SUCCEEDED(IMFMediaTimeRange_GetEnd(loaded, parts - 1, &end))) now->buffered = number(end);
        IMFMediaTimeRange_Release(loaded);
    }
    DWORD width = 0, height = 0;
    if (IMFMediaEngine_HasVideo(p->engine)) IMFMediaEngine_GetNativeVideoSize(p->engine, &width, &height);
    now->width = (int)width;
    now->height = (int)height;
    now->frame_ms = 0.0;
    now->state = IMFMediaEngine_IsEnded(p->engine) ? KUI_PLAYER_ENDED
               : !p->playing                       ? KUI_PLAYER_PAUSED
               : stage < MF_MEDIA_ENGINE_READY_HAVE_FUTURE_DATA ? KUI_PLAYER_WAITING
                                                                : KUI_PLAYER_PLAYING;
}

bool kui_player_system_ready(void *player) {
    WindowsPlayer *p = player;
    look_for_picture(p);
    return p->fresh;
}

bool kui_player_system_picture(void *player, int width, int height, KuiPlayerPicture *out) {
    WindowsPlayer *p = player;
    kui_player_system_done(p);
    DWORD w = 0, h = 0;
    IMFMediaEngine_GetNativeVideoSize(p->engine, &w, &h);
    if (w == 0 || h == 0) return false;
    int want_w = 0, want_h = 0;
    kui_player_fit((int)w, (int)h, width, height, &want_w, &want_h);
    if (want_w == 0) { want_w = (int)w; want_h = (int)h; }
    if (p->bitmap == NULL || p->bitmap_w != want_w || p->bitmap_h != want_h) {
        if (p->bitmap != NULL) IWICBitmap_Release(p->bitmap);
        p->bitmap = NULL;
        if (FAILED(IWICImagingFactory_CreateBitmap(p->pictures, (UINT)want_w, (UINT)want_h, &GUID_WICPixelFormat32bppBGRA,
                                                   WICBitmapCacheOnDemand, &p->bitmap))) return false;
        p->bitmap_w = want_w;
        p->bitmap_h = want_h;
    }
    RECT all = {0, 0, want_w, want_h};
    MFARGB black = {0, 0, 0, 255};
    p->fresh = false;
    if (FAILED(IMFMediaEngine_TransferVideoFrame(p->engine, (IUnknown *)p->bitmap, NULL, &all, &black))) return false;
    WICRect part = {0, 0, want_w, want_h};
    if (FAILED(IWICBitmap_Lock(p->bitmap, &part, WICBitmapLockRead, &p->lock))) return false;
    UINT stride = 0, size = 0;
    BYTE *pixels = NULL;
    if (FAILED(IWICBitmapLock_GetStride(p->lock, &stride)) || FAILED(IWICBitmapLock_GetDataPointer(p->lock, &size, &pixels))) {
        kui_player_system_done(p);
        return false;
    }
    *out = (KuiPlayerPicture){want_w, want_h, stride, true, pixels};
    return true;
}

void kui_player_system_done(void *player) {
    WindowsPlayer *p = player;
    if (p->lock != NULL) IWICBitmapLock_Release(p->lock);
    p->lock = NULL;
}
