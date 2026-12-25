/* A window as a Windows screen reader sees it: this thread runs the app, and another one reads and
 * presses it through UI Automation, as Narrator and NVDA do. Needs a desktop. */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <uiautomation.h>
#include <SDL3/SDL.h>
#include <stdio.h>
#include "kui/kui.h"

enum { GIFT = 10, SEND = 11, VOLUME = 12, UNAVAILABLE = 13 };

static struct { bool gift; int sent; int volume; } state = {false, 0, 40};
static volatile LONG finished, failures;

#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); InterlockedIncrement(&failures); } } while (0)

static KuiNode control(KuiApp app, KuiNode root, const char *key, const char *role, const char *name, int msg, int flags) {
    KuiNode node = kui_node(app, KUI_BOX, root, key);
    kui_node_f32(app, node, KUI_PROP_WIDTH, 200.0);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, 30.0);
    kui_node_role(app, node, role);
    kui_node_label(app, node, name);
    if (flags != 0) kui_node_flag(app, node, flags, true);
    kui_node_msg(app, node, msg);
    return node;
}

static void build(KuiApp app) {
    char text[32];
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    control(app, root, "gift", "checkbox", "Gift wrap", GIFT, state.gift ? KUI_FLAG_SELECTED : 0);
    snprintf(text, sizeof(text), "%d%%", state.volume);
    kui_node_value_text(app, control(app, root, "volume", "slider", "Volume", VOLUME, 0), text);
    control(app, root, "unavailable", "button", "Unavailable", UNAVAILABLE, KUI_FLAG_DISABLED);
    control(app, root, "send", "button", "Send", SEND, 0);
    KuiNode sent = kui_node(app, KUI_TEXT, root, "sent");
    snprintf(text, sizeof(text), "Sent %d", state.sent);
    kui_node_text(app, sent, text);
    kui_frame_end(app);
}

static IUIAutomation *automation;

/* The control with this name, or NULL. The window builds its tree when a reader first asks, so this waits. */
static IUIAutomationElement *find(HWND window, const wchar_t *name) {
    VARIANT wanted;
    VariantInit(&wanted);
    wanted.vt = VT_BSTR;
    wanted.bstrVal = SysAllocString(name);
    IUIAutomationCondition *named = NULL;
    IUIAutomationElement *found = NULL;
    IUIAutomation_CreatePropertyCondition(automation, UIA_NamePropertyId, wanted, &named);
    for (int i = 0; i < 50 && named != NULL && found == NULL; i++) {
        IUIAutomationElement *root = NULL;
        if (i > 0) Sleep(100);
        if (FAILED(IUIAutomation_ElementFromHandle(automation, window, &root)) || root == NULL) continue;
        IUIAutomationElement_FindFirst(root, TreeScope_Descendants, named, &found);
        IUIAutomationElement_Release(root);
    }
    if (named != NULL) IUIAutomationCondition_Release(named);
    VariantClear(&wanted);
    return found;
}

static CONTROLTYPEID type_of(IUIAutomationElement *element) {
    CONTROLTYPEID type = 0;
    if (element != NULL) IUIAutomationElement_get_CurrentControlType(element, &type);
    return type;
}

static void *pattern(IUIAutomationElement *element, PATTERNID id, const IID *iid) {
    void *found = NULL;
    if (element != NULL) IUIAutomationElement_GetCurrentPatternAs(element, id, iid, &found);
    return found;
}

static DWORD WINAPI read_window(void *data) {
    HWND window = data;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    CHECK(SUCCEEDED(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&automation)));
    if (automation != NULL) {
        IUIAutomationElement *send = find(window, L"Send");
        CHECK(send != NULL && type_of(send) == UIA_ButtonControlTypeId);
        RECT place = {0}, outer = {0};
        if (send != NULL) IUIAutomationElement_get_CurrentBoundingRectangle(send, &place);
        GetWindowRect(window, &outer);
        CHECK(place.right > place.left && place.left >= outer.left && place.bottom <= outer.bottom);
        IUIAutomationInvokePattern *press = pattern(send, UIA_InvokePatternId, &IID_IUIAutomationInvokePattern);
        CHECK(press != NULL && SUCCEEDED(IUIAutomationInvokePattern_Invoke(press)));
        CHECK(find(window, L"Sent 1") != NULL);

        IUIAutomationElement *gift = find(window, L"Gift wrap");
        CHECK(type_of(gift) == UIA_CheckBoxControlTypeId);
        IUIAutomationTogglePattern *box = pattern(gift, UIA_TogglePatternId, &IID_IUIAutomationTogglePattern);
        enum ToggleState toggled = ToggleState_Indeterminate;
        CHECK(box != NULL && SUCCEEDED(IUIAutomationTogglePattern_get_CurrentToggleState(box, &toggled)) && toggled == ToggleState_Off);
        CHECK(box != NULL && SUCCEEDED(IUIAutomationTogglePattern_Toggle(box)));
        for (int i = 0; i < 50 && box != NULL && toggled != ToggleState_On; i++) {
            Sleep(100);
            IUIAutomationTogglePattern_get_CurrentToggleState(box, &toggled);
        }
        CHECK(toggled == ToggleState_On);

        IUIAutomationElement *volume = find(window, L"Volume");
        CHECK(type_of(volume) == UIA_SliderControlTypeId);
        IUIAutomationRangeValuePattern *range = pattern(volume, UIA_RangeValuePatternId, &IID_IUIAutomationRangeValuePattern);
        double value = 0.0;
        CHECK(range != NULL && SUCCEEDED(IUIAutomationRangeValuePattern_get_CurrentValue(range, &value)) && value == 40.0);

        BOOL enabled = TRUE;
        IUIAutomationElement *unavailable = find(window, L"Unavailable");
        CHECK(unavailable != NULL && SUCCEEDED(IUIAutomationElement_get_CurrentIsEnabled(unavailable, &enabled)) && !enabled);
    }
    InterlockedExchange(&finished, 1);
    return 0;
}

int main(void) {
    KuiApp app = kui_app_create("Screen reader test", 320, 240, 0);
    if (app == 0) { fprintf(stderr, "no window\n"); return 1; }
    build(app);
    HWND window = FindWindowW(NULL, L"Screen reader test");
    CHECK(window != NULL);
    HANDLE reader = window != NULL ? CreateThread(NULL, 0, read_window, window, 0, NULL) : NULL;
    ULONGLONG limit = GetTickCount64() + 60000;
    while (reader != NULL && !finished && GetTickCount64() < limit) {
        if (!kui_event_poll(app, 10.0) || !kui_event_activated(app)) continue;
        if (kui_event_msg(app) == GIFT) state.gift = !state.gift;
        if (kui_event_msg(app) == SEND) state.sent++;
        CHECK(kui_event_msg(app) != UNAVAILABLE);
        build(app);
    }
    CHECK(finished);
    /* A reader that hangs must not keep the process. */
    if (!finished) ExitProcess(1);
    kui_app_destroy(app);
    if (failures == 0) printf("Windows screen reader tests passed\n");
    return failures != 0;
}
