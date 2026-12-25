/* The parts of the Windows Runtime's own library that the engine uses. It is opened at run time, so no app
 * links another library. system_win32.c holds the functions. */
#ifndef KUI_WINRT_WIN32_H
#define KUI_WINRT_WIN32_H

#include <stdbool.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <roapi.h>
#include <winstring.h>

typedef struct {
    bool tried, ready;
    HRESULT(WINAPI *initialize)(RO_INIT_TYPE);
    HRESULT(WINAPI *factory)(HSTRING, REFIID, void **);
    HRESULT(WINAPI *activate)(HSTRING, IInspectable **);
    HRESULT(WINAPI *string)(PCNZWCH, UINT32, HSTRING *);
    HRESULT(WINAPI *release)(HSTRING);
    HRESULT(WINAPI *compare)(HSTRING, HSTRING, INT32 *);
} KuiWinrt;

extern KuiWinrt kui_winrt;
/* False on a system that lacks it. */
bool kui_winrt_open(void);
HSTRING kui_wide(const wchar_t *text);
HSTRING kui_hstring(const char *text, size_t length);
bool kui_winrt_factory(const wchar_t *name, REFIID interface_id, void **out);
/* What QueryInterface answers for an object of the engine that has one interface of its own. */
HRESULT kui_winrt_answers(void *self, REFIID wanted, REFIID own, void **out, LONG *references);
#endif
