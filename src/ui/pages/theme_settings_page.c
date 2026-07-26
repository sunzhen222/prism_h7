#include "page.h"

#include <stdio.h>
#include <string.h>

#include "device_settings.h"
#include "navigation_bar.h"
#include "user_memory.h"
#include "user_utils.h"

typedef struct {
    bool valueChanged;
} ThemeSettingsPageValues_t;

static void ThemeSettingsPageInit(void);
static void ThemeSettingsPageDeinit(void);
static void ThemeSettingsPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void ThemeDropdownEventCallback(lv_event_t *event);

static const char *g_themeDropdownOptions = "Aurora Glass\nPearl Liquid Glass";

Page_t g_themeSettingsPage = {
    .init = ThemeSettingsPageInit,
    .deinit = ThemeSettingsPageDeinit,
    .msgHandler = ThemeSettingsPageMsgHandler,
    .fullScreen = false,
};

static void ThemeSettingsPageInit(void)
{
    ThemeSettingsPageValues_t *values = SRAM_MALLOC(sizeof(ThemeSettingsPageValues_t));
    lv_obj_t *object;

    memset(values, 0, sizeof(ThemeSettingsPageValues_t));
    lv_obj_set_user_data(GetPageBackground(), values);
    CreateGeneralNavigationBar();

    object = lv_label_create(GetPageBackground());
    lv_label_set_text(object, "Theme");
    lv_obj_align(object, LV_ALIGN_TOP_MID, 0, 60);

    object = lv_label_create(GetPageBackground());
    lv_label_set_text(object, "Home Page");
    lv_obj_align(object, LV_ALIGN_TOP_LEFT, 32, 118);

    object = lv_dropdown_create(GetPageBackground());
    lv_obj_set_size(object, 190, 32);
    lv_obj_align(object, LV_ALIGN_TOP_MID, 0, 150);
    lv_dropdown_set_options(object, g_themeDropdownOptions);
    lv_dropdown_set_selected(object, DeviceSettingsGetTheme());
    lv_obj_add_event_cb(object, ThemeDropdownEventCallback, LV_EVENT_VALUE_CHANGED, NULL);
}

static void ThemeSettingsPageDeinit(void)
{
    ThemeSettingsPageValues_t *values = lv_obj_get_user_data(GetPageBackground());

    if (values->valueChanged) {
        SaveDeviceSettings();
    }
    SRAM_FREE(values);
}

static void ThemeSettingsPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(code);
    UNUSED(data);
    UNUSED(dataLen);
}

static void ThemeDropdownEventCallback(lv_event_t *event)
{
    ThemeSettingsPageValues_t *values = lv_obj_get_user_data(GetPageBackground());
    lv_obj_t *dropdown = lv_event_get_target(event);
    DeviceTheme_t theme = lv_dropdown_get_selected(dropdown);

    DeviceSettingsSetTheme(theme);
    values->valueChanged = true;
    printf("theme: %u\n", theme);
}
