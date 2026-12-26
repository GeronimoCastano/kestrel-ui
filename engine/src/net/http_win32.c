/* HTTP on Windows through WinHTTP: the system's proxies and certificate store apply, and no extra
 * library ships with the app. */
#include "net/http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <winhttp.h>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#ifndef WINHTTP_OPTION_DECOMPRESSION
#define WINHTTP_OPTION_DECOMPRESSION 118
#endif

static HINTERNET g_session;
static SDL_Semaphore *g_slots;

static wchar_t *wide(const char *text) {
    int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    wchar_t *out = length > 0 ? calloc((size_t)length, sizeof(wchar_t)) : NULL;
    if (out != NULL) MultiByteToWideChar(CP_UTF8, 0, text, -1, out, length);
    return out;
}

/* The response headers as "Name: value\n" lines. */
static char *response_headers(HINTERNET call) {
    DWORD size = 0;
    WinHttpQueryHeaders(call, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, NULL, &size,
                        WINHTTP_NO_HEADER_INDEX);
    wchar_t *raw = size > 0 ? calloc(1, size + sizeof(wchar_t)) : NULL;
    char *out = NULL;
    if (raw != NULL && WinHttpQueryHeaders(call, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                                           raw, &size, WINHTTP_NO_HEADER_INDEX)) {
        int length = WideCharToMultiByte(CP_UTF8, 0, raw, -1, NULL, 0, NULL, NULL);
        out = length > 0 ? calloc((size_t)length, 1) : NULL;
        if (out != NULL) WideCharToMultiByte(CP_UTF8, 0, raw, -1, out, length, NULL, NULL);
    }
    free(raw);
    return out;
}

static HINTERNET open_call(const KuiHttpRequest *request, HINTERNET *connection) {
    wchar_t *url = wide(request->url), *method = wide(request->method), *host = NULL;
    HINTERNET call = NULL;
    URL_COMPONENTS parts = {.dwStructSize = sizeof(parts), .dwHostNameLength = (DWORD)-1,
                            .dwUrlPathLength = (DWORD)-1, .dwExtraInfoLength = (DWORD)-1};
    if (url != NULL && method != NULL && WinHttpCrackUrl(url, 0, 0, &parts) && parts.dwHostNameLength > 0) {
        host = calloc(parts.dwHostNameLength + 1, sizeof(wchar_t));
        if (host != NULL) memcpy(host, parts.lpszHostName, parts.dwHostNameLength * sizeof(wchar_t));
        /* The path runs on into the query string, up to a fragment that the server never sees. */
        wchar_t *path = parts.lpszUrlPath;
        wchar_t *fragment = path != NULL ? wcschr(path, L'#') : NULL;
        if (fragment != NULL) *fragment = L'\0';
        *connection = host != NULL ? WinHttpConnect(g_session, host, parts.nPort, 0) : NULL;
        if (*connection != NULL) {
            call = WinHttpOpenRequest(*connection, method, path, NULL, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES,
                                      parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
        }
    }
    free(host);
    free(method);
    free(url);
    return call;
}

static void add_headers(HINTERNET call, const char *headers) {
    wchar_t *lines = wide(headers);
    for (wchar_t *line = lines; line != NULL && *line != L'\0';) {
        wchar_t *end = wcschr(line, L'\n');
        if (end != NULL) *end = L'\0';
        if (*line != L'\0')
            WinHttpAddRequestHeaders(call, line, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
        line = end != NULL ? end + 1 : NULL;
    }
    free(lines);
}

static int win_main(void *data) {
    KuiHttpRequest *request = data;
    SDL_WaitSemaphore(g_slots);
    HINTERNET connection = NULL, call = g_session != NULL ? open_call(request, &connection) : NULL;
    unsigned char *body = NULL;
    size_t length = 0, cap = 0;
    char *headers = NULL, *temp = NULL;
    SDL_IOStream *file = NULL;
    int status = 0;
    if (request->save_path != NULL && SDL_asprintf(&temp, "%s.part", request->save_path) > 0)
        file = SDL_IOFromFile(temp, "wb");
    bool ok = call != NULL && (request->save_path == NULL || file != NULL);
    if (ok) {
        /* Windows 8.1 and later unpack gzip themselves; older systems get plain bodies. */
        DWORD all = 3;
        WinHttpSetOption(call, WINHTTP_OPTION_DECOMPRESSION, &all, sizeof(all));
        add_headers(call, request->headers);
        DWORD sent = request->body != NULL ? (DWORD)strlen(request->body) : 0;
        ok = WinHttpSendRequest(call, WINHTTP_NO_ADDITIONAL_HEADERS, 0, request->body, sent, sent, 0) &&
             WinHttpReceiveResponse(call, NULL);
    }
    if (ok) {
        DWORD code = 0, size = sizeof(code);
        WinHttpQueryHeaders(call, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &code, &size, WINHTTP_NO_HEADER_INDEX);
        headers = response_headers(call);
        unsigned char chunk[16384];
        DWORD got = 0;
        while ((ok = WinHttpReadData(call, chunk, sizeof(chunk), &got)) && got > 0) {
            if (!kui_http_progress(request, got)) { ok = false; break; }
            if (file != NULL) {
                if (SDL_WriteIO(file, chunk, got) != got) { ok = false; break; }
                continue;
            }
            if (length + got > cap) {
                size_t grown_cap = cap == 0 ? 16384 : cap * 2;
                unsigned char *grown = realloc(body, grown_cap);
                if (grown == NULL) { ok = false; break; }
                body = grown;
                cap = grown_cap;
            }
            memcpy(body + length, chunk, got);
            length += got;
        }
        if (ok) status = (int)code;
    }
    if (call != NULL) WinHttpCloseHandle(call);
    if (connection != NULL) WinHttpCloseHandle(connection);
    if (file != NULL) {
        bool closed = SDL_CloseIO(file);
        if (closed && status >= 200 && status < 300 && SDL_RenamePath(temp, request->save_path)) {
            /* saved */
        } else {
            if (status >= 200 && status < 300) status = 0;
            SDL_RemovePath(temp);
        }
    }
    SDL_free(temp);
    SDL_SignalSemaphore(g_slots);
    kui_http_finish(request, status, body, length, headers, headers != NULL ? strlen(headers) : 0);
    free(headers);
    free(body);
    return 0;
}

void kui_http_backend_start(KuiHttpRequest *request) {
    /* Requests start on the app's thread, so this runs before any request thread. */
    if (g_slots == NULL) {
        g_slots = SDL_CreateSemaphore(6);
        g_session = WinHttpOpen(L"KestrelUI", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
        if (g_session == NULL) /* before Windows 8.1 */
            g_session = WinHttpOpen(L"KestrelUI", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, 0);
        if (g_session != NULL) WinHttpSetTimeouts(g_session, 60000, 60000, 60000, 60000);
    }
    SDL_Thread *thread = SDL_CreateThread(win_main, "kui-http", request);
    if (thread == NULL) kui_http_finish(request, 0, NULL, 0, NULL, 0);
    else SDL_DetachThread(thread);
}
