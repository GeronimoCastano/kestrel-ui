/* Sharing, location, unlocking and notifications on Windows 10 and later, through the system's own interfaces. Its entry points
 * are found at run time, so no app links another library. */
#include "../internal.h"
#define COBJMACROS
#include "winrt_win32.h"
#include <asyncinfo.h>
#include <windows.applicationmodel.datatransfer.h>
#include <windows.data.xml.dom.h>
#include <windows.devices.geolocation.h>
#include <windows.security.credentials.ui.h>
#include <windows.storage.h>
#include <windows.ui.notifications.h>
#include <stdio.h>
#include <time.h>

typedef __x_ABI_CWindows_CApplicationModel_CDataTransfer_CIDataTransferManager Manager;
typedef __x_ABI_CWindows_CApplicationModel_CDataTransfer_CIDataRequestedEventArgs Requested;
typedef __x_ABI_CWindows_CApplicationModel_CDataTransfer_CIDataRequest Request;
typedef __x_ABI_CWindows_CApplicationModel_CDataTransfer_CIDataPackage Package;
typedef __x_ABI_CWindows_CApplicationModel_CDataTransfer_CIDataPackagePropertySet Properties;
typedef __FITypedEventHandler_2_Windows__CApplicationModel__CDataTransfer__CDataTransferManager_Windows__CApplicationModel__CDataTransfer__CDataRequestedEventArgs OnRequest;
typedef __FITypedEventHandler_2_Windows__CApplicationModel__CDataTransfer__CDataTransferManager_Windows__CApplicationModel__CDataTransfer__CDataRequestedEventArgsVtbl OnRequestVtbl;
typedef __x_ABI_CWindows_CStorage_CIStorageItem Item;
typedef __FIIterable_1_Windows__CStorage__CIStorageItem Items;
typedef __FIIterable_1_Windows__CStorage__CIStorageItemVtbl ItemsVtbl;
typedef __FIIterator_1_Windows__CStorage__CIStorageItem Cursor;
typedef __FIIterator_1_Windows__CStorage__CIStorageItemVtbl CursorVtbl;
typedef __x_ABI_CWindows_CData_CXml_CDom_CIXmlDocument Document;
typedef __x_ABI_CWindows_CData_CXml_CDom_CIXmlDocumentIO DocumentReader;
typedef __x_ABI_CWindows_CUI_CNotifications_CIToastNotificationManagerStatics Toasts;
typedef __x_ABI_CWindows_CUI_CNotifications_CIToastNotificationManagerStatics2 Toasts2;
typedef __x_ABI_CWindows_CUI_CNotifications_CIToastNotificationHistory History;
typedef __x_ABI_CWindows_CUI_CNotifications_CIToastNotificationFactory ToastFactory;
typedef __x_ABI_CWindows_CUI_CNotifications_CIScheduledToastNotificationFactory LaterFactory;
typedef __x_ABI_CWindows_CUI_CNotifications_CIToastNotifier Notifier;
typedef __x_ABI_CWindows_CUI_CNotifications_CIToastNotification Toast;
typedef __x_ABI_CWindows_CUI_CNotifications_CIToastNotification2 Toast2;
typedef __x_ABI_CWindows_CUI_CNotifications_CIScheduledToastNotification Later;
typedef __x_ABI_CWindows_CUI_CNotifications_CIScheduledToastNotification2 Later2;
typedef __FIVectorView_1_Windows__CUI__CNotifications__CScheduledToastNotification LaterList;

/* The headers only declare the ids for C, and MinGW's leave out these two interfaces. */
static const IID ID_AGILE = {0x94ea2b94, 0xe9cc, 0x49e0, {0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90}};
static const IID ID_ASYNC = {0x00000036, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
static const IID ID_FILES = {0x5984c710, 0xdaf2, 0x43c8, {0x8b, 0xb4, 0xa4, 0xd3, 0xea, 0xcf, 0xd0, 0x3f}};
static const IID ID_HELLO = {0xaf4f3f91, 0x564c, 0x4ddc, {0xb8, 0xb5, 0x97, 0x34, 0x47, 0x62, 0x7c, 0x65}};
static const IID ID_HELLO_ASKED = {0xfd596ffd, 0x2318, 0x558f, {0x9d, 0xbe, 0xd2, 0x1d, 0xf4, 0x37, 0x64, 0xa5}};
static const IID ID_HELLO_WINDOW = {0x39e050c3, 0x4e74, 0x441a, {0x8d, 0xc0, 0xb8, 0x11, 0x04, 0xdf, 0x94, 0x9c}};
static const IID ID_INSPECTABLE = {0xaf86e2e0, 0xb12d, 0x4c6a, {0x9c, 0x5a, 0xd7, 0xaa, 0x65, 0x10, 0x1e, 0x90}};
static const IID ID_INTEROP = {0x3a3dcd6c, 0x3eab, 0x43dc, {0xbc, 0xde, 0x45, 0x67, 0x1c, 0xe8, 0x00, 0xc8}};
static const IID ID_ITEM = {0x4207a996, 0xca2f, 0x42f7, {0xbd, 0xe8, 0x8b, 0x10, 0x45, 0x7a, 0x7f, 0x30}};
static const IID ID_ITEM_CURSOR = {0x05b487c2, 0x3830, 0x5d3c, {0x98, 0xda, 0x25, 0xfa, 0x11, 0x54, 0x2d, 0xbd}};
static const IID ID_ITEM_LIST = {0xbb8b8418, 0x65d1, 0x544b, {0xb0, 0x83, 0x6d, 0x17, 0x2f, 0x56, 0x8c, 0x73}};
static const IID ID_LOCATOR = {0xa9c3bf62, 0x4524, 0x4989, {0x8a, 0xa9, 0xde, 0x01, 0x9d, 0x2e, 0x55, 0x1f}};
static const IID ID_MANAGER = {0xa5caee9b, 0x8708, 0x49d1, {0x8d, 0x36, 0x67, 0xd2, 0x5a, 0x8d, 0xa0, 0x0c}};
static const IID ID_ON_REQUEST = {0xec6f9cc8, 0x46d0, 0x5e0e, {0xb4, 0xd2, 0x7d, 0x77, 0x73, 0xae, 0x37, 0xa0}};
static const IID ID_PACKAGE = {0x61ebf5c7, 0xefea, 0x4346, {0x95, 0x54, 0x98, 0x1d, 0x7e, 0x19, 0x8f, 0xfe}};
static const IID ID_UNKNOWN = {0x00000000, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
static const IID ID_DOCUMENT = {0xf7f3a506, 0x1e87, 0x42d6, {0xbc, 0xfb, 0xb8, 0xc8, 0x09, 0xfa, 0x54, 0x94}};
static const IID ID_DOCUMENT_READER = {0x6cd0e74e, 0xee65, 0x4489, {0x9e, 0xbf, 0xca, 0x43, 0xe8, 0x7b, 0xa6, 0x37}};
static const IID ID_LATER_2 = {0xa66ea09c, 0x31b4, 0x43b0, {0xb5, 0xdd, 0x7a, 0x40, 0xe8, 0x53, 0x63, 0xb1}};
static const IID ID_LATER_FACTORY = {0xe7bed191, 0x0bb9, 0x4189, {0x83, 0x94, 0x31, 0x76, 0x1b, 0x47, 0x6f, 0xd7}};
static const IID ID_TOAST_2 = {0x9dfb9fd1, 0x143a, 0x490e, {0x90, 0xbf, 0xb9, 0xfb, 0xa7, 0x13, 0x2d, 0xe7}};
static const IID ID_TOAST_FACTORY = {0x04124b20, 0x82c6, 0x4229, {0xb1, 0x09, 0xfd, 0x9e, 0xd4, 0x66, 0x2b, 0x53}};
static const IID ID_TOASTS = {0x50ac103f, 0xd235, 0x4598, {0xbb, 0xef, 0x98, 0xfe, 0x4d, 0x1a, 0x3a, 0xd4}};
static const IID ID_TOASTS_2 = {0x7ab93c52, 0x0e48, 0x4750, {0xba, 0x9d, 0x1a, 0x41, 0x13, 0x98, 0x18, 0x47}};

typedef struct FileStatics FileStatics;
typedef struct {
    HRESULT(STDMETHODCALLTYPE *QueryInterface)(FileStatics *, REFIID, void **);
    ULONG(STDMETHODCALLTYPE *AddRef)(FileStatics *);
    ULONG(STDMETHODCALLTYPE *Release)(FileStatics *);
    HRESULT(STDMETHODCALLTYPE *GetIids)(FileStatics *, ULONG *, IID **);
    HRESULT(STDMETHODCALLTYPE *GetRuntimeClassName)(FileStatics *, HSTRING *);
    HRESULT(STDMETHODCALLTYPE *GetTrustLevel)(FileStatics *, TrustLevel *);
    HRESULT(STDMETHODCALLTYPE *GetFileFromPathAsync)(FileStatics *, HSTRING,
                                                     __FIAsyncOperation_1_Windows__CStorage__CStorageFile **);
} FileStaticsVtbl;
struct FileStatics { const FileStaticsVtbl *lpVtbl; };

typedef __x_ABI_CWindows_CSecurity_CCredentials_CUI_CIUserConsentVerifierStatics Hello;
#ifdef __MINGW32__
typedef __FIAsyncOperation_1_UserConsentVerificationResult Asked;
#else
typedef __FIAsyncOperation_1_Windows__CSecurity__CCredentials__CUI__CUserConsentVerificationResult Asked;
#endif
typedef struct HelloWindow HelloWindow;
typedef struct {
    HRESULT(STDMETHODCALLTYPE *QueryInterface)(HelloWindow *, REFIID, void **);
    ULONG(STDMETHODCALLTYPE *AddRef)(HelloWindow *);
    ULONG(STDMETHODCALLTYPE *Release)(HelloWindow *);
    HRESULT(STDMETHODCALLTYPE *GetIids)(HelloWindow *, ULONG *, IID **);
    HRESULT(STDMETHODCALLTYPE *GetRuntimeClassName)(HelloWindow *, HSTRING *);
    HRESULT(STDMETHODCALLTYPE *GetTrustLevel)(HelloWindow *, TrustLevel *);
    HRESULT(STDMETHODCALLTYPE *RequestVerificationForWindowAsync)(HelloWindow *, HWND, HSTRING, REFIID, void **);
} HelloWindowVtbl;
struct HelloWindow { const HelloWindowVtbl *lpVtbl; };

typedef struct Interop Interop;
typedef struct {
    HRESULT(STDMETHODCALLTYPE *QueryInterface)(Interop *, REFIID, void **);
    ULONG(STDMETHODCALLTYPE *AddRef)(Interop *);
    ULONG(STDMETHODCALLTYPE *Release)(Interop *);
    HRESULT(STDMETHODCALLTYPE *GetForWindow)(Interop *, HWND, REFIID, void **);
    HRESULT(STDMETHODCALLTYPE *ShowShareUIForWindow)(Interop *, HWND);
} InteropVtbl;
struct Interop { const InteropVtbl *lpVtbl; };

KuiWinrt kui_winrt;

bool kui_winrt_open(void) {
    if (!kui_winrt.tried) {
        kui_winrt.tried = true;
        HMODULE library = LoadLibraryW(L"combase.dll");
        if (library != NULL) {
            kui_winrt.initialize = (void *)GetProcAddress(library, "RoInitialize");
            kui_winrt.factory = (void *)GetProcAddress(library, "RoGetActivationFactory");
            kui_winrt.activate = (void *)GetProcAddress(library, "RoActivateInstance");
            kui_winrt.string = (void *)GetProcAddress(library, "WindowsCreateString");
            kui_winrt.release = (void *)GetProcAddress(library, "WindowsDeleteString");
            kui_winrt.compare = (void *)GetProcAddress(library, "WindowsCompareStringOrdinal");
        }
        kui_winrt.ready = kui_winrt.initialize != NULL && kui_winrt.factory != NULL && kui_winrt.activate != NULL &&
                        kui_winrt.string != NULL && kui_winrt.release != NULL && kui_winrt.compare != NULL;
    }
    return kui_winrt.ready;
}

HSTRING kui_wide(const wchar_t *text) {
    HSTRING made = NULL;
    if (FAILED(kui_winrt.string(text, (UINT32)wcslen(text), &made))) return NULL;
    return made;
}

HSTRING kui_hstring(const char *text, size_t length) {
    int units = length > 0 ? MultiByteToWideChar(CP_UTF8, 0, text, (int)length, NULL, 0) : 0;
    wchar_t *buffer = SDL_calloc((size_t)units + 1, sizeof(*buffer));
    if (buffer == NULL) return NULL;
    if (units > 0) MultiByteToWideChar(CP_UTF8, 0, text, (int)length, buffer, units);
    HSTRING made = kui_wide(buffer);
    SDL_free(buffer);
    return made;
}

bool kui_winrt_factory(const wchar_t *name, REFIID interface_id, void **out) {
    HSTRING type = kui_wide(name);
    HRESULT result = kui_winrt.factory(type, interface_id, out);
    kui_winrt.release(type);
    return SUCCEEDED(result);
}

/* Waits for the operation. The caller reads its result. */
static bool finished(IUnknown *operation, int milliseconds) {
    IAsyncInfo *info = NULL;
    if (FAILED(IUnknown_QueryInterface(operation, &ID_ASYNC, (void **)&info))) return false;
    AsyncStatus status = Started;
    for (int waited = 0; waited < milliseconds; waited += 5) {
        if (FAILED(IAsyncInfo_get_Status(info, &status)) || status != Started) break;
        Sleep(5);
    }
    if (status == Started) IAsyncInfo_Cancel(info);
    IAsyncInfo_Release(info);
    return status == Completed;
}

/* A list of files that Windows walks through. Its cursor holds the list. */
typedef struct {
    Items items;
    LONG references;
    UINT32 count;
    Item *item[64];
} FileList;

typedef struct {
    Cursor cursor;
    LONG references;
    FileList *files;
    UINT32 at;
} FileCursor;

HRESULT kui_winrt_answers(void *self, REFIID wanted, REFIID own, void **out, LONG *references) {
    if (out == NULL) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(wanted, own) && !IsEqualIID(wanted, &ID_UNKNOWN) && !IsEqualIID(wanted, &ID_INSPECTABLE) &&
        !IsEqualIID(wanted, &ID_AGILE)) return E_NOINTERFACE;
    InterlockedIncrement(references);
    *out = self;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE cursor_query(Cursor *self, REFIID id, void **out) {
    return kui_winrt_answers(self, id, &ID_ITEM_CURSOR, out, &((FileCursor *)self)->references);
}
static ULONG STDMETHODCALLTYPE cursor_add(Cursor *self) { return (ULONG)InterlockedIncrement(&((FileCursor *)self)->references); }
static ULONG STDMETHODCALLTYPE cursor_release(Cursor *self) {
    FileCursor *cursor = (FileCursor *)self;
    LONG left = InterlockedDecrement(&cursor->references);
    if (left == 0) {
        cursor->files->items.lpVtbl->Release(&cursor->files->items);
        SDL_free(cursor);
    }
    return (ULONG)left;
}
static HRESULT STDMETHODCALLTYPE cursor_iids(Cursor *self, ULONG *count, IID **ids) {
    (void)self;
    *count = 0;
    *ids = NULL;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE cursor_class(Cursor *self, HSTRING *name) { (void)self; *name = NULL; return S_OK; }
static HRESULT STDMETHODCALLTYPE cursor_trust(Cursor *self, TrustLevel *level) { (void)self; *level = BaseTrust; return S_OK; }
static HRESULT STDMETHODCALLTYPE cursor_current(Cursor *self, Item **item) {
    FileCursor *cursor = (FileCursor *)self;
    *item = NULL;
    if (cursor->at >= cursor->files->count) return E_BOUNDS;
    *item = cursor->files->item[cursor->at];
    IUnknown_AddRef((IUnknown *)*item);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE cursor_has(Cursor *self, boolean *has) {
    *has = ((FileCursor *)self)->at < ((FileCursor *)self)->files->count;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE cursor_move(Cursor *self, boolean *has) {
    FileCursor *cursor = (FileCursor *)self;
    if (cursor->at < cursor->files->count) cursor->at++;
    return cursor_has(self, has);
}
static HRESULT STDMETHODCALLTYPE cursor_many(Cursor *self, UINT32 room, Item **items, UINT32 *given) {
    FileCursor *cursor = (FileCursor *)self;
    *given = 0;
    while (*given < room && cursor->at < cursor->files->count) {
        Item *item = cursor->files->item[cursor->at++];
        IUnknown_AddRef((IUnknown *)item); /* a macro, which reads its argument twice */
        items[(*given)++] = item;
    }
    return S_OK;
}
static CursorVtbl g_cursor = {cursor_query, cursor_add, cursor_release, cursor_iids, cursor_class, cursor_trust,
                              cursor_current, cursor_has, cursor_move, cursor_many};

static HRESULT STDMETHODCALLTYPE files_query(Items *self, REFIID id, void **out) {
    return kui_winrt_answers(self, id, &ID_ITEM_LIST, out, &((FileList *)self)->references);
}
static ULONG STDMETHODCALLTYPE files_add(Items *self) { return (ULONG)InterlockedIncrement(&((FileList *)self)->references); }
static ULONG STDMETHODCALLTYPE files_release(Items *self) {
    FileList *files = (FileList *)self;
    LONG left = InterlockedDecrement(&files->references);
    if (left == 0) {
        for (UINT32 i = 0; i < files->count; i++) IUnknown_Release((IUnknown *)files->item[i]);
        SDL_free(files);
    }
    return (ULONG)left;
}
static HRESULT STDMETHODCALLTYPE files_iids(Items *self, ULONG *count, IID **ids) {
    (void)self;
    *count = 0;
    *ids = NULL;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE files_class(Items *self, HSTRING *name) { (void)self; *name = NULL; return S_OK; }
static HRESULT STDMETHODCALLTYPE files_trust(Items *self, TrustLevel *level) { (void)self; *level = BaseTrust; return S_OK; }
static HRESULT STDMETHODCALLTYPE files_first(Items *self, Cursor **out) {
    FileCursor *cursor = SDL_calloc(1, sizeof(*cursor));
    *out = NULL;
    if (cursor == NULL) return E_OUTOFMEMORY;
    cursor->cursor.lpVtbl = &g_cursor;
    cursor->references = 1;
    cursor->files = (FileList *)self;
    files_add(self);
    *out = &cursor->cursor;
    return S_OK;
}
static ItemsVtbl g_files = {files_query, files_add, files_release, files_iids, files_class, files_trust, files_first};

static Item *file_item(const char *path, size_t length) {
    FileStatics *statics = NULL;
    if (!kui_winrt_factory(L"Windows.Storage.StorageFile", &ID_FILES, (void **)&statics))
        return NULL;
    /* Windows takes only its own separator here. */
    char *own = SDL_calloc(1, length + 1);
    for (size_t i = 0; own != NULL && i < length; i++) own[i] = path[i] == '/' ? '\\' : path[i];
    HSTRING name = own != NULL ? kui_hstring(own, length) : NULL;
    SDL_free(own);
    __FIAsyncOperation_1_Windows__CStorage__CStorageFile *operation = NULL;
    __x_ABI_CWindows_CStorage_CIStorageFile *file = NULL;
    Item *item = NULL;
    if (SUCCEEDED(statics->lpVtbl->GetFileFromPathAsync(statics, name, &operation)) && operation != NULL) {
        if (finished((IUnknown *)operation, 5000)) operation->lpVtbl->GetResults(operation, &file);
        operation->lpVtbl->Release(operation);
    }
    if (file != NULL) {
        file->lpVtbl->QueryInterface(file, &ID_ITEM, (void **)&item);
        file->lpVtbl->Release(file);
    }
    kui_winrt.release(name);
    statics->lpVtbl->Release(statics);
    return item;
}

/* What the sheet asks for once it is open. */
static struct {
    HSTRING title, text;
    FileList *files;
    Manager *manager;
    HWND window;
} g_shared;

static bool fill(Package *package) {
    Properties *properties = NULL;
    if (SUCCEEDED(package->lpVtbl->get_Properties(package, &properties)) && properties != NULL) {
        /* Without a title the sheet shows an error. */
        properties->lpVtbl->put_Title(properties, g_shared.title);
        properties->lpVtbl->Release(properties);
    }
    bool given = g_shared.text != NULL && SUCCEEDED(package->lpVtbl->SetText(package, g_shared.text));
    if (g_shared.files != NULL)
        given = SUCCEEDED(package->lpVtbl->SetStorageItemsReadOnly(package, &g_shared.files->items)) || given;
    return given;
}

static HRESULT STDMETHODCALLTYPE request_query(OnRequest *self, REFIID id, void **out) {
    static LONG kept = 1;
    return kui_winrt_answers(self, id,
        &ID_ON_REQUEST,
        out, &kept);
}
/* The handler lives as long as the program. */
static ULONG STDMETHODCALLTYPE request_add(OnRequest *self) { (void)self; return 2; }
static ULONG STDMETHODCALLTYPE request_release(OnRequest *self) { (void)self; return 1; }
static HRESULT STDMETHODCALLTYPE request_invoke(OnRequest *self, Manager *manager, Requested *event) {
    (void)self; (void)manager;
    Request *request = NULL;
    Package *package = NULL;
    HRESULT result = event->lpVtbl->get_Request(event, &request);
    if (FAILED(result) || request == NULL) return result;
    if (SUCCEEDED(request->lpVtbl->get_Data(request, &package)) && package != NULL) {
        fill(package);
        package->lpVtbl->Release(package);
    }
    request->lpVtbl->Release(request);
    return S_OK;
}
static OnRequestVtbl g_on_request_calls = {request_query, request_add, request_release, request_invoke};
static OnRequest g_on_request = {&g_on_request_calls};

static bool prepare(const char *title, const char *text, const char *files, KuiAppRec *app) {
    if (g_shared.title != NULL) kui_winrt.release(g_shared.title);
    if (g_shared.text != NULL) kui_winrt.release(g_shared.text);
    if (g_shared.files != NULL) files_release(&g_shared.files->items);
    g_shared.title = g_shared.text = NULL;
    g_shared.files = NULL;
    g_shared.title = kui_hstring(title, strlen(title));
    if (text[0] != '\0') g_shared.text = kui_hstring(text, strlen(text));
    if (files[0] == '\0') return true;
    FileList *list = SDL_calloc(1, sizeof(*list));
    if (list == NULL) return false;
    list->items.lpVtbl = &g_files;
    list->references = 1;
    g_shared.files = list;
    for (const char *line = files; *line != '\0';) {
        size_t length = strcspn(line, "\n");
        if (length > 0 && list->count < SDL_arraysize(list->item)) {
            Item *item = file_item(line, length);
            if (item == NULL) {
                if (app != NULL) kui_system_error(app, "a file to share could not be read");
                return false;
            }
            list->item[list->count++] = item;
        }
        line += length + (line[length] == '\n');
    }
    return true;
}

static bool clip(UINT format, const void *head, size_t head_size, const void *body, size_t size) {
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, head_size + size);
    unsigned char *at = memory != NULL ? GlobalLock(memory) : NULL;
    if (at != NULL) {
        if (head_size > 0) memcpy(at, head, head_size);
        memcpy(at + head_size, body, size);
        GlobalUnlock(memory);
        if (SetClipboardData(format, memory) != NULL) return true; /* Windows owns it now */
    }
    if (memory != NULL) GlobalFree(memory);
    return false;
}

/* Old programs read a bitmap, which has no transparency, and newer ones the PNG beside it. */
bool kui_system_copy_image(KuiAppRec *app, const unsigned char *pixels, int width, int height, const void *png, size_t size) {
    HWND window = app->window == NULL ? NULL : (HWND)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    size_t row = ((size_t)width * 3 + 3) & ~(size_t)3, total = row * (size_t)height;
    unsigned char *flat = SDL_calloc(1, total);
    if (flat == NULL) return false;
    for (int y = 0; y < height; y++) {
        const unsigned char *from = pixels + (size_t)y * (size_t)width * 4;
        unsigned char *to = flat + row * (size_t)(height - 1 - y);
        for (int x = 0; x < width; x++, from += 4, to += 3)
            for (int c = 0; c < 3; c++) to[c] = (unsigned char)((from[2 - c] * from[3] + 255 * (255 - from[3]) + 127) / 255);
    }
    BITMAPINFOHEADER head = {.biSize = sizeof(head), .biWidth = width, .biHeight = height, .biPlanes = 1,
                             .biBitCount = 24, .biCompression = BI_RGB, .biSizeImage = (DWORD)total};
    bool open = false;
    for (int tries = 0; tries < 10 && !(open = OpenClipboard(window)); tries++) Sleep(10); /* another program has it */
    bool done = false;
    if (open) {
        EmptyClipboard();
        if (png != NULL) clip(RegisterClipboardFormatW(L"PNG"), NULL, 0, png, size);
        done = clip(CF_DIB, &head, sizeof(head), flat, total);
        CloseClipboard();
    }
    SDL_free(flat);
    return done;
}

/* Windows shows PDF files itself, and its viewer has the print dialog. */
bool kui_system_print(KuiAppRec *app, const KuiPrintJob *job) {
    return kui_print_open(app, job);
}

bool kui_system_share(KuiAppRec *app, const char *text, const char *files) {
    HWND window = app->window == NULL ? NULL : (HWND)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (window == NULL || !kui_winrt_open()) return false;
    /* SDL may have chosen the kind of thread already, which is fine. */
    kui_winrt.initialize(RO_INIT_SINGLETHREADED);
    Interop *interop = NULL;
    if (!kui_winrt_factory(L"Windows.ApplicationModel.DataTransfer.DataTransferManager", &ID_INTEROP,
                 (void **)&interop)) return false;
    bool shown = prepare(SDL_GetWindowTitle(app->window), text, files, app);
    if (shown && (g_shared.manager == NULL || g_shared.window != window)) {
        if (g_shared.manager != NULL) g_shared.manager->lpVtbl->Release(g_shared.manager);
        g_shared.manager = NULL;
        g_shared.window = window;
        EventRegistrationToken token;
        shown = SUCCEEDED(interop->lpVtbl->GetForWindow(interop, window,
                    &ID_MANAGER,
                    (void **)&g_shared.manager)) &&
                SUCCEEDED(g_shared.manager->lpVtbl->add_DataRequested(g_shared.manager, &g_on_request, &token));
    }
    shown = shown && SUCCEEDED(interop->lpVtbl->ShowShareUIForWindow(interop, window));
    interop->lpVtbl->Release(interop);
    return shown;
}

/* For engine/tests/test_system.c: fills a package as the sheet would, and counts what Windows took. -1
 * means that this Windows has no packages. */
int kui_system_win32_package(const char *text, const char *files) {
    if (!kui_winrt_open()) return -1;
    kui_winrt.initialize(RO_INIT_MULTITHREADED);
    HSTRING type = kui_wide(L"Windows.ApplicationModel.DataTransfer.DataPackage");
    IInspectable *made = NULL;
    Package *package = NULL;
    HRESULT result = kui_winrt.activate(type, &made);
    kui_winrt.release(type);
    if (FAILED(result) || made == NULL) return -1;
    IInspectable_QueryInterface(made, &ID_PACKAGE, (void **)&package);
    IInspectable_Release(made);
    if (package == NULL) return -1;
    int count = 0;
    if (prepare("Test", text, files, NULL) && fill(package))
        count = (g_shared.text != NULL) + (g_shared.files != NULL ? (int)g_shared.files->count : 0);
    package->lpVtbl->Release(package);
    return count;
}

typedef struct {
    KuiApp app;
    int id;
} Question;

static int SDLCALL locate(void *data) {
    Question question = *(Question *)data;
    SDL_free(data);
    bool found = false;
    DOUBLE latitude = 0, longitude = 0, metres = 0;
    HRESULT result = kui_winrt.initialize(RO_INIT_MULTITHREADED);
    IInspectable *made = NULL;
    __x_ABI_CWindows_CDevices_CGeolocation_CIGeolocator *locator = NULL;
    __FIAsyncOperation_1_Windows__CDevices__CGeolocation__CGeoposition *operation = NULL;
    __x_ABI_CWindows_CDevices_CGeolocation_CIGeoposition *position = NULL;
    __x_ABI_CWindows_CDevices_CGeolocation_CIGeocoordinate *coordinate = NULL;
    HSTRING type = kui_wide(L"Windows.Devices.Geolocation.Geolocator");
    if (SUCCEEDED(result)) result = kui_winrt.activate(type, &made);
    kui_winrt.release(type);
    if (SUCCEEDED(result) && made != NULL) {
        result = IInspectable_QueryInterface(made, &ID_LOCATOR, (void **)&locator);
        IInspectable_Release(made);
    }
    if (SUCCEEDED(result) && locator != NULL) result = locator->lpVtbl->GetGeopositionAsync(locator, &operation);
    if (SUCCEEDED(result) && operation != NULL) {
        finished((IUnknown *)operation, 60000);
        result = operation->lpVtbl->GetResults(operation, &position);
        operation->lpVtbl->Release(operation);
    }
    if (SUCCEEDED(result) && position != NULL) {
        result = position->lpVtbl->get_Coordinate(position, &coordinate);
        position->lpVtbl->Release(position);
    }
    if (SUCCEEDED(result) && coordinate != NULL) {
        if (SUCCEEDED(coordinate->lpVtbl->get_Latitude(coordinate, &latitude)) &&
            SUCCEEDED(coordinate->lpVtbl->get_Longitude(coordinate, &longitude))) {
            coordinate->lpVtbl->get_Accuracy(coordinate, &metres);
            found = true;
        }
        coordinate->lpVtbl->Release(coordinate);
    }
    if (locator != NULL) locator->lpVtbl->Release(locator);
    if (found) kui_answer_place(question.app, question.id, latitude, longitude, metres);
    else
        kui_answer_push(question.app, question.id, KUI_ANSWER_FAILED,
                        result == E_ACCESSDENIED ? "Location is turned off for desktop apps in Settings, Privacy, Location."
                                                 : "Windows could not find the location.");
    return 0;
}

bool kui_system_locate(KuiAppRec *app, int id) {
    if (!kui_winrt_open()) return false;
    Question *question = SDL_malloc(sizeof(*question));
    if (question == NULL) return false;
    *question = (Question){app->handle, id};
    SDL_Thread *thread = SDL_CreateThread(locate, "kui-location", question);
    if (thread == NULL) {
        SDL_free(question);
        return false;
    }
    SDL_DetachThread(thread);
    return true;
}

typedef struct {
    KuiApp app;
    int id;
    HWND window;
    char reason[];
} Lock;

/* Windows Hello: a face, a finger or its PIN. Windows 11 puts the question above the app's window; Windows 10 lacks
 * that call and picks a place itself. */
static int SDLCALL unlock(void *data) {
    static const wchar_t NAME[] = L"Windows.Security.Credentials.UI.UserConsentVerifier";
    Lock *lock = data;
    HelloWindow *above = NULL;
    Hello *hello = NULL;
    Asked *asked = NULL;
    __x_ABI_CWindows_CSecurity_CCredentials_CUI_CUserConsentVerificationResult said = UserConsentVerificationResult_DeviceNotPresent;
    HRESULT result = kui_winrt.initialize(RO_INIT_MULTITHREADED);
    HSTRING reason = kui_hstring(lock->reason, strlen(lock->reason));
    if (SUCCEEDED(result) && kui_winrt_factory(NAME, &ID_HELLO_WINDOW, (void **)&above)) {
        result = above->lpVtbl->RequestVerificationForWindowAsync(above, lock->window, reason, &ID_HELLO_ASKED, (void **)&asked);
        above->lpVtbl->Release(above);
    } else if (SUCCEEDED(result) && kui_winrt_factory(NAME, &ID_HELLO, (void **)&hello)) {
        result = hello->lpVtbl->RequestVerificationAsync(hello, reason, &asked);
        hello->lpVtbl->Release(hello);
    } else result = E_NOINTERFACE;
    kui_winrt.release(reason);
    if (SUCCEEDED(result) && asked != NULL) {
        /* Windows closes its question after a while. The limit is for one that never ends. */
        if (!finished((IUnknown *)asked, 10 * 60 * 1000) || FAILED(asked->lpVtbl->GetResults(asked, &said)))
            said = UserConsentVerificationResult_Canceled;
        asked->lpVtbl->Release(asked);
    }
    const char *why = said == UserConsentVerificationResult_NotConfiguredForUser ? "Set up Windows Hello in Settings, Accounts, Sign-in options."
                      : said == UserConsentVerificationResult_DisabledByPolicy   ? "Windows Hello is turned off on this computer."
                      : said == UserConsentVerificationResult_DeviceBusy         ? "Windows Hello is busy. Try again."
                                                                                 : "This computer has no Windows Hello.";
    if (said == UserConsentVerificationResult_Verified) kui_answer_push(lock->app, lock->id, KUI_ANSWER_GIVEN, "yes");
    else if (said == UserConsentVerificationResult_Canceled || said == UserConsentVerificationResult_RetriesExhausted)
        kui_answer_push(lock->app, lock->id, KUI_ANSWER_CLOSED, "");
    else kui_answer_push(lock->app, lock->id, KUI_ANSWER_FAILED, why);
    SDL_free(lock);
    return 0;
}

bool kui_system_unlock(KuiAppRec *app, int id, const char *reason) {
    if (!kui_winrt_open()) return false;
    size_t size = strlen(reason) + 1;
    Lock *lock = SDL_malloc(sizeof(*lock) + size);
    if (lock == NULL) return false;
    lock->app = app->handle;
    lock->id = id;
    lock->window = SDL_GetPointerProperty(SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    memcpy(lock->reason, reason, size);
    SDL_Thread *thread = SDL_CreateThread(unlock, "kui-unlock", lock);
    if (thread == NULL) {
        SDL_free(lock);
        return false;
    }
    SDL_DetachThread(thread);
    return true;
}

/* Without an installer Windows knows an app by these keys of the signed-in user: its name for
 * notifications, and an address of its own that starts it when the person taps one. */
static bool registered(wchar_t *id, int room) {
    static bool done;
    wchar_t program[MAX_PATH], title[256], key[512], value[MAX_PATH + 16];
    if (MultiByteToWideChar(CP_UTF8, 0, kui_instance_id(), -1, id, room) <= 0 || id[0] == L'\0') return false;
    if (done) return true;
    DWORD length = GetModuleFileNameW(NULL, program, MAX_PATH);
    if (length == 0 || length == MAX_PATH) return false;
    if (kui_instance_title()[0] == '\0' || MultiByteToWideChar(CP_UTF8, 0, kui_instance_title(), -1, title, 256) <= 0)
        swprintf(title, 256, L"%ls", id);
    unsigned long long hash = kui_name_hash(kui_instance_id());
#define SET(name, text) (RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, text, (DWORD)((wcslen(text) + 1) * sizeof(wchar_t))) == ERROR_SUCCESS)
    swprintf(key, 512, L"Software\\Classes\\AppUserModelId\\%ls", id);
    done = SET(L"DisplayName", title);
    /* Packaging puts the icon beside the program. */
    swprintf(value, MAX_PATH + 16, L"%ls", program);
    wcscpy(wcsrchr(value, L'\\') + 1, L"app.ico");
    if (GetFileAttributesW(value) != INVALID_FILE_ATTRIBUTES) done = SET(L"IconUri", value) && done;
    swprintf(key, 512, L"Software\\Classes\\kui-%016llx", hash);
    done = SET(NULL, title) && SET(L"URL Protocol", L"") && done;
    swprintf(key, 512, L"Software\\Classes\\kui-%016llx\\shell\\open\\command", hash);
    swprintf(value, MAX_PATH + 16, L"\"%ls\" \"%%1\"", program);
    done = SET(NULL, value) && done;
#undef SET
    return done;
}

typedef struct {
    char *text;
    size_t length, room;
} Text;

static void put(Text *out, const char *words) {
    size_t length = strlen(words);
    if (out->length + length + 1 > out->room) {
        size_t room = (out->length + length + 1) * 2;
        char *grown = SDL_realloc(out->text, room);
        if (grown == NULL) return;
        out->text = grown;
        out->room = room;
    }
    memcpy(out->text + out->length, words, length + 1);
    out->length += length;
}

static void put_escaped(Text *out, const char *words, bool link) {
    for (; *words != '\0'; words++) {
        unsigned char c = (unsigned char)*words;
        char one[8] = {(char)c, '\0'};
        if (link && !SDL_isalnum(c) && strchr("-_.~", c) == NULL) SDL_snprintf(one, sizeof(one), "%%%02X", c);
        /* XML has no spelling for the other control characters. */
        else if (c == '&' || c == '<' || c == '>' || c == '"' || c == '\n') SDL_snprintf(one, sizeof(one), "&#%d;", c);
        else if (c < 32) one[0] = ' ';
        put(out, one);
    }
}

static Document *toast_document(const KuiNotice *notice) {
    Text xml = {0};
    char address[32];
    SDL_snprintf(address, sizeof(address), "kui-%016llx:", (unsigned long long)kui_name_hash(kui_instance_id()));
    put(&xml, "<toast activationType=\"protocol\" launch=\"");
    put(&xml, address);
    put_escaped(&xml, notice->link, true);
    put(&xml, "\"><visual><binding template=\"ToastGeneric\"><text>");
    put_escaped(&xml, notice->title, false);
    put(&xml, "</text><text>");
    put_escaped(&xml, notice->body, false);
    put(&xml, "</text></binding></visual></toast>");
    if (xml.text == NULL) return NULL;
    HSTRING type = kui_wide(L"Windows.Data.Xml.Dom.XmlDocument"), words = kui_hstring(xml.text, xml.length);
    IInspectable *made = NULL;
    DocumentReader *reader = NULL;
    Document *document = NULL;
    if (SUCCEEDED(kui_winrt.activate(type, &made)) && made != NULL) {
        if (SUCCEEDED(IInspectable_QueryInterface(made, &ID_DOCUMENT_READER, (void **)&reader))) {
            if (SUCCEEDED(reader->lpVtbl->LoadXml(reader, words)))
                IInspectable_QueryInterface(made, &ID_DOCUMENT, (void **)&document);
            reader->lpVtbl->Release(reader);
        }
        IInspectable_Release(made);
    }
    kui_winrt.release(words);
    kui_winrt.release(type);
    SDL_free(xml.text);
    return document;
}

/* Windows takes at most 16 characters for the name of a message. */
static HSTRING tag_of(const char *key) {
    wchar_t tag[17];
    swprintf(tag, 17, L"%016llx", (unsigned long long)kui_name_hash(key));
    return kui_wide(tag);
}

static bool show_now(Notifier *notifier, Document *document, HSTRING tag) {
    ToastFactory *make = NULL;
    Toast *toast = NULL;
    Toast2 *named = NULL;
    if (!kui_winrt_factory(L"Windows.UI.Notifications.ToastNotification", &ID_TOAST_FACTORY, (void **)&make)) return false;
    bool shown = SUCCEEDED(make->lpVtbl->CreateToastNotification(make, document, &toast));
    make->lpVtbl->Release(make);
    if (!shown) return false;
    if (SUCCEEDED(toast->lpVtbl->QueryInterface(toast, &ID_TOAST_2, (void **)&named))) {
        named->lpVtbl->put_Tag(named, tag);
        named->lpVtbl->put_Group(named, tag);
        named->lpVtbl->Release(named);
    }
    shown = SUCCEEDED(notifier->lpVtbl->Show(notifier, toast));
    toast->lpVtbl->Release(toast);
    return shown;
}

static bool show_later(Notifier *notifier, Document *document, HSTRING tag, double at) {
    LaterFactory *make = NULL;
    Later *later = NULL;
    Later2 *named = NULL;
    if (!kui_winrt_factory(L"Windows.UI.Notifications.ScheduledToastNotification", &ID_LATER_FACTORY, (void **)&make)) return false;
    /* Windows counts from 1601 in steps of 100 nanoseconds. */
    __x_ABI_CWindows_CFoundation_CDateTime when = {.UniversalTime = ((INT64)at + 11644473600) * 10000000};
    bool planned = SUCCEEDED(make->lpVtbl->CreateScheduledToastNotification(make, document, when, &later));
    make->lpVtbl->Release(make);
    if (!planned) return false;
    later->lpVtbl->put_Id(later, tag);
    if (SUCCEEDED(later->lpVtbl->QueryInterface(later, &ID_LATER_2, (void **)&named))) {
        named->lpVtbl->put_Tag(named, tag);
        named->lpVtbl->put_Group(named, tag);
        named->lpVtbl->Release(named);
    }
    planned = SUCCEEDED(notifier->lpVtbl->AddToSchedule(notifier, later));
    later->lpVtbl->Release(later);
    return planned;
}

/* Counts the waiting messages with this name, and takes them back if asked to. */
static int waiting(Notifier *notifier, HSTRING tag, bool take_back) {
    LaterList *list = NULL;
    UINT32 count = 0;
    int found = 0;
    if (FAILED(notifier->lpVtbl->GetScheduledToastNotifications(notifier, &list)) || list == NULL) return 0;
    list->lpVtbl->get_Size(list, &count);
    for (UINT32 i = 0; i < count; i++) {
        Later *later = NULL;
        HSTRING id = NULL;
        INT32 differs = 1;
        if (FAILED(list->lpVtbl->GetAt(list, i, &later)) || later == NULL) continue;
        if (SUCCEEDED(later->lpVtbl->get_Id(later, &id)) && SUCCEEDED(kui_winrt.compare(id, tag, &differs)) && differs == 0) {
            found++;
            if (take_back) notifier->lpVtbl->RemoveFromSchedule(notifier, later);
        }
        kui_winrt.release(id);
        later->lpVtbl->Release(later);
    }
    list->lpVtbl->Release(list);
    return found;
}

static Notifier *notifier_of(Toasts **toasts, HSTRING *id) {
    wchar_t name[256];
    Notifier *notifier = NULL;
    *toasts = NULL;
    *id = NULL;
    if (!kui_winrt_open() || !registered(name, 256)) return NULL;
    kui_winrt.initialize(RO_INIT_SINGLETHREADED);
    if (!kui_winrt_factory(L"Windows.UI.Notifications.ToastNotificationManager", &ID_TOASTS, (void **)toasts)) return NULL;
    *id = kui_wide(name);
    if (SUCCEEDED((*toasts)->lpVtbl->CreateToastNotifierWithId(*toasts, *id, &notifier)) && notifier != NULL) return notifier;
    kui_winrt.release(*id);
    (*toasts)->lpVtbl->Release(*toasts);
    return NULL;
}

enum { AHEAD = 60 };

bool kui_system_notify(KuiAppRec *app, const KuiNotice *notice) {
    Toasts *toasts;
    HSTRING id;
    Notifier *notifier = notifier_of(&toasts, &id);
    if (notifier == NULL) return false;
    kui_instance_expect_taps(app->handle);
    enum __x_ABI_CWindows_CUI_CNotifications_CNotificationSetting setting = NotificationSetting_Enabled;
    bool shown = false;
    /* Windows does not know an app before its first message, and then this call fails. */
    if (SUCCEEDED(notifier->lpVtbl->get_Setting(notifier, &setting)) && setting != NotificationSetting_Enabled)
        kui_system_error(app, "notifications are turned off for this app in the system's settings");
    else {
        Document *document = toast_document(notice);
        HSTRING tag = tag_of(notice->key);
        waiting(notifier, tag, true);
        if (document != NULL) {
            shown = notice->at > 0 ? show_later(notifier, document, tag, notice->at) : show_now(notifier, document, tag);
            /* Windows has no messages that come back, so the next ones are planned too. */
            double at = notice->at;
            for (int i = 1; shown && notice->days != 0 && i < AHEAD; i++) {
                at = kui_notice_next(notice->at, notice->days, at);
                shown = show_later(notifier, document, tag, at);
            }
            document->lpVtbl->Release(document);
        }
        kui_winrt.release(tag);
    }
    notifier->lpVtbl->Release(notifier);
    toasts->lpVtbl->Release(toasts);
    kui_winrt.release(id);
    return shown;
}

bool kui_system_notify_allowed(KuiAppRec *app, int id, bool ask) {
    (void)ask;
    Toasts *toasts;
    HSTRING name;
    Notifier *notifier = notifier_of(&toasts, &name);
    if (notifier == NULL) return false;
    enum __x_ABI_CWindows_CUI_CNotifications_CNotificationSetting setting = NotificationSetting_Enabled;
    bool off = SUCCEEDED(notifier->lpVtbl->get_Setting(notifier, &setting)) && setting != NotificationSetting_Enabled;
    notifier->lpVtbl->Release(notifier);
    toasts->lpVtbl->Release(toasts);
    kui_winrt.release(name);
    kui_answer_push(app->handle, id, KUI_ANSWER_GIVEN, off ? "no" : "yes");
    return true;
}

bool kui_system_skip_backup(const char *path) {
    (void)path;
    return true;
}

bool kui_system_notify_cancel(KuiAppRec *app, const char *key) {
    (void)app;
    Toasts *toasts;
    Toasts2 *more = NULL;
    History *history = NULL;
    HSTRING id;
    Notifier *notifier = notifier_of(&toasts, &id);
    if (notifier == NULL) return false;
    HSTRING tag = tag_of(key);
    waiting(notifier, tag, true);
    if (SUCCEEDED(toasts->lpVtbl->QueryInterface(toasts, &ID_TOASTS_2, (void **)&more))) {
        if (SUCCEEDED(more->lpVtbl->get_History(more, &history)) && history != NULL) {
            history->lpVtbl->RemoveGroupedTagWithId(history, tag, tag, id);
            history->lpVtbl->Release(history);
        }
        more->lpVtbl->Release(more);
    }
    kui_winrt.release(tag);
    notifier->lpVtbl->Release(notifier);
    toasts->lpVtbl->Release(toasts);
    kui_winrt.release(id);
    return true;
}

/* For engine/tests/test_system.c: how many messages with this key wait, or -1 where Windows has none. */
int kui_system_win32_waiting(const char *key) {
    Toasts *toasts;
    HSTRING id;
    Notifier *notifier = notifier_of(&toasts, &id);
    if (notifier == NULL) return -1;
    HSTRING tag = tag_of(key);
    int count = waiting(notifier, tag, false);
    kui_winrt.release(tag);
    notifier->lpVtbl->Release(notifier);
    toasts->lpVtbl->Release(toasts);
    kui_winrt.release(id);
    return count;
}

bool kui_system_region(char *text, size_t size) {
    wchar_t region[16] = L"", first[8] = L"0", format[80] = L"HH";
    int (WINAPI *named)(LPWSTR, int) = NULL;
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    /* Windows 10 has the region apart from the formats since version 1709. */
    if (kernel != NULL) *(FARPROC *)&named = GetProcAddress(kernel, "GetUserDefaultGeoName");
    if (named == NULL || named(region, 16) == 0) GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SISO3166CTRYNAME, region, 16);
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK, first, 8);
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SSHORTTIME, format, 80);
    /* A number such as 150 stands for a part of the world. */
    bool country = wcslen(region) == 2;
    SDL_snprintf(text, size, "%c%c %d %d", country ? (char)region[0] : ' ', country ? (char)region[1] : ' ', (int)(first[0] - L'0') % 7,
                 wcschr(format, L'H') != NULL ? 24 : 12);
    if (!country) SDL_memmove(text, text + 2, strlen(text + 2) + 1);
    return true;
}
