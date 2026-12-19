#include "kui/kui.h"
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "FAIL %d: %s\n", __LINE__, #condition); failures++; } } while (0)

int main(void) {
    KuiApp app = kui_app_create("native-controls", 640, 480, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;
    CHECK(!kui_native_control_available(app, KUI_NATIVE_POPUP_MENU));
    CHECK(!kui_native_control_available(app, KUI_NATIVE_ALERT));
    CHECK(kui_native_popup_menu(app, "One\nTwo", 20, 20) == -1);
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    {
        /* A script answers headless menus by label; a "-" line is a separator that
         * still counts toward item indices. */
        const char *path = "native_ui_menu_script.jsonl";
        FILE *script = fopen(path, "wb");
        CHECK(script != NULL);
        if (script != NULL) {
            fputs("{\"type\":\"menu\",\"choose\":\"Mute\"}\n{\"type\":\"menu\",\"choose\":\"Absent\"}\n", script);
            fclose(script);
            kui_script(app, path);
            remove(path);
            CHECK(kui_native_popup_menu(app, "Contact info\nSearch\n-\nMute", 20, 20) == 3);
            CHECK(kui_native_popup_menu(app, "One\nTwo", 20, 20) == -1);
            CHECK(kui_native_popup_menu(app, "One\nTwo", 20, 20) == -1);
        }
    }
    CHECK(kui_native_color(app, 0xFF6366F1) == -1);
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(kui_native_alert(app, "Title", "Message", "OK|Cancel") == -1);
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(!kui_native_control_available(app, KUI_NATIVE_PICKER));
    CHECK(!kui_native_control_available(app, KUI_NATIVE_TOGGLE));
    CHECK(kui_native_picker(app, "Pick", "One\nTwo", 0) == -1);
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(kui_native_toggle(app, "Toggle", "Message", 1) == -1);
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(!kui_native_control_available(app, KUI_NATIVE_LIST));
    CHECK(kui_native_list(app, "List", "One\nTwo", 0) == -1);
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(!kui_native_control_available(app, KUI_NATIVE_TABS));
    CHECK(!kui_native_control_available(app, KUI_NATIVE_GLASS));
    CHECK(!kui_native_glass_styled(app, "Glass", "Body", 1, 0x5522D3EE, 34.0, true));
    CHECK(!kui_native_glass_cluster(app, "Approve", "Later", 0, 0, 26.0, 12.0));
    CHECK(kui_native_glass_selection(app) == -1);
    CHECK(!kui_native_window_material(app, KUI_WINDOW_MATERIAL_MICA));
    CHECK(kui_native_tabs(app, "Tabs", "One\nTwo", 0) == -1);
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(!kui_native_notify(app, "Title", "Body"));
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(!kui_native_tabbar_show(app, "One\nTwo", 0));
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(kui_native_tabbar_height(app) == 0);
    CHECK(!kui_native_haptic(app, KUI_HAPTIC_LIGHT));
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(!kui_native_control_available(app, KUI_NATIVE_BUTTON));
    CHECK(!kui_native_button(app, "add", "square.and.pencil", "New event", 1, 0x993D31FF, 2003));
    CHECK(!kui_native_button_group(app, "header", "video\nphone", "Video\nCall", 800));
    CHECK(!kui_native_control_available(app, KUI_NATIVE_DATE_PICKER));
    kui_frame_begin(app);
    (void)kui_node(app, KUI_BOX, 0, "when");
    kui_frame_end(app);
    CHECK(!kui_native_date_picker(app, "absent", KUI_DATE_PICKER_DATE, 20261208, 0, 2010));
    CHECK(strstr(kui_native_error(app), "no node") != NULL);
    CHECK(!kui_native_date_picker(app, "when", KUI_DATE_PICKER_DATE, 20261208, 0, 2010));
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(kui_native_date_value(app, "when") == -1);
    CHECK(kui_native_time_value(app, "when") == -1);
    CHECK(!kui_native_date_picker(app, "when", KUI_DATE_PICKER_DATE, 20261340, 0, 2010));
    CHECK(strstr(kui_native_error(app), "valid yyyymmdd date") != NULL);
    CHECK(!kui_native_date_picker(app, "when", KUI_DATE_PICKER_DATE, 20270229, 0, 2010));
    CHECK(strstr(kui_native_error(app), "valid yyyymmdd date") != NULL);
    CHECK(!kui_native_date_picker(app, "when", KUI_DATE_PICKER_DATE, 20280229, 0, 2010));
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(!kui_native_date_picker(app, "when", KUI_DATE_PICKER_DATE_TIME, 20261208, 2400, 2010));
    CHECK(strstr(kui_native_error(app), "valid hhmm time") != NULL);
    CHECK(!kui_native_date_picker(app, "when", KUI_DATE_PICKER_DATE_TIME, 20261208, 960, 2010));
    CHECK(strstr(kui_native_error(app), "valid hhmm time") != NULL);
    CHECK(!kui_native_date_picker(app, "when", KUI_DATE_PICKER_TIME, 0, 930, 2010));
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    CHECK(!kui_native_date_picker(app, "when", 7, 20261208, 930, 2010));
    CHECK(strstr(kui_native_error(app), "mode") != NULL);
    CHECK(!kui_native_control_available(app, KUI_NATIVE_SWITCH));
    CHECK(!kui_native_switch(app, "absent", 1, 2011));
    CHECK(strstr(kui_native_error(app), "no node") != NULL);
    CHECK(!kui_native_switch(app, "when", 1, 2011));
    CHECK(strstr(kui_native_error(app), "headless") != NULL);
    kui_app_destroy(app);
    if (failures == 0) printf("native UI tests passed\n");
    return failures != 0;
}
