#include "page.h"

#include <string.h>

#include "device_settings.h"
#include "navigation_bar.h"
#include "play_music.h"
#include "user_memory.h"
#include "user_utils.h"

typedef struct {
    bool valueChanged;
} VolumeSettingsPageValues_t;

static void VolumeSettingsPageInit(void);
static void VolumeSettingsPageDeinit(void);
static void VolumeSettingsPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void VolumeSliderHandler(lv_event_t *event);

Page_t g_volumeSettingsPage = {
    .init = VolumeSettingsPageInit,
    .deinit = VolumeSettingsPageDeinit,
    .msgHandler = VolumeSettingsPageMsgHandler,
    .fullScreen = false,
};

static void VolumeSettingsPageInit(void)
{
    VolumeSettingsPageValues_t *values;
    lv_obj_t *object;

    values = SRAM_MALLOC(sizeof(VolumeSettingsPageValues_t));
    memset(values, 0, sizeof(VolumeSettingsPageValues_t));
    lv_obj_set_user_data(GetPageBackground(), values);
    CreateGeneralNavigationBar();
    PlayMusicSetVolume(DeviceSettingsGetVolume());

    object = lv_label_create(GetPageBackground());
    lv_label_set_text(object, "Volume");
    lv_obj_align(object, LV_ALIGN_TOP_MID, 0, 60);

    object = lv_label_create(GetPageBackground());
    lv_label_set_text(object, LV_SYMBOL_VOLUME_MID);
    lv_obj_set_style_text_color(object, lv_color_hex(0x8a86b8), 0);
    lv_obj_align(object, LV_ALIGN_TOP_LEFT, 27, 118);

    object = lv_label_create(GetPageBackground());
    lv_label_set_text(object, LV_SYMBOL_VOLUME_MAX);
    lv_obj_set_style_text_color(object, lv_color_hex(0x8a86b8), 0);
    lv_obj_align(object, LV_ALIGN_TOP_RIGHT, -27, 118);

    object = lv_slider_create(GetPageBackground());
    lv_obj_set_size(object, 220, 5);
    lv_obj_align(object, LV_ALIGN_TOP_MID, 0, 124);
    lv_slider_set_range(object, 0, 100);
    lv_slider_set_value(object, DeviceSettingsGetVolume(), LV_ANIM_OFF);
    lv_obj_set_style_bg_color(object, lv_color_hex(0x34304e), LV_PART_MAIN);
    lv_obj_set_style_bg_color(object, lv_color_hex(0x7b61ff), LV_PART_INDICATOR);
    lv_obj_add_event_cb(object, VolumeSliderHandler, LV_EVENT_VALUE_CHANGED, NULL);
}

static void VolumeSettingsPageDeinit(void)
{
    VolumeSettingsPageValues_t *values;

    values = lv_obj_get_user_data(GetPageBackground());
    if (values->valueChanged) {
        SaveDeviceSettings();
    }
    SRAM_FREE(values);
}

static void VolumeSettingsPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(code);
    UNUSED(data);
    UNUSED(dataLen);
}

static void VolumeSliderHandler(lv_event_t *event)
{
    VolumeSettingsPageValues_t *values;
    lv_obj_t *slider;
    int32_t volume;

    values = lv_obj_get_user_data(GetPageBackground());
    slider = lv_event_get_target(event);
    volume = lv_slider_get_value(slider);
    PlayMusicSetVolume((uint8_t)volume);
    DeviceSettingsSetVolume((uint32_t)volume);
    values->valueChanged = true;
}
