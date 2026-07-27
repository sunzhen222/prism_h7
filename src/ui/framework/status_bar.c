#include "status_bar.h"

#include "images_declare.h"
#include "battery.h"
#include "lvgl.h"
#include "ui_msg.h"
#include "user_assert.h"

static const lv_image_dsc_t *GetWifiSignalImageByRssi(int8_t rssi);

static lv_obj_t *g_statusBar;
static lv_obj_t *g_batteryImage;
static lv_obj_t *g_batteryPad;
static lv_obj_t *g_wifiImage;
static lv_obj_t *g_loraSignalImage;
static lv_timer_t *g_batteryPadTimer;

static void BatteryPadTimerFunc(lv_timer_t *timer);

lv_obj_t *GetStatusBar(void)
{
    return g_statusBar;
}

void SetStatusBarBackgroundTransparent(bool transparent)
{
    if (transparent) {
        lv_obj_set_style_bg_opa(g_statusBar, LV_OPA_TRANSP, 0);
    } else {
        lv_obj_set_style_bg_opa(g_statusBar, LV_OPA_COVER, 0);
    }
}

void CreateStatusBar(void)
{
    g_statusBar = lv_obj_create(lv_screen_active());
    lv_obj_set_size(g_statusBar, lv_display_get_horizontal_resolution(NULL),
                    STATUS_BAR_HEIGHT);
    lv_obj_set_style_bg_opa(g_statusBar, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(g_statusBar, 0, 0);

    g_batteryImage = lv_image_create(g_statusBar);
    lv_image_set_src(g_batteryImage, &img_battery);
    lv_obj_align(g_batteryImage, LV_ALIGN_RIGHT_MID, -10, 0);
    g_batteryPad = lv_obj_create(g_batteryImage);
    lv_obj_align(g_batteryPad, LV_ALIGN_TOP_LEFT, 4, 4);
    lv_obj_set_size(g_batteryPad, 0, 10);
    lv_obj_set_style_radius(g_batteryPad, 2, LV_PART_MAIN);
    lv_obj_set_style_border_width(g_batteryPad, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(g_batteryPad, lv_color_white(), LV_PART_MAIN);
    lv_obj_clear_flag(g_batteryPad, LV_OBJ_FLAG_SCROLLABLE);

    g_wifiImage = lv_image_create(g_statusBar);
    lv_image_set_src(g_wifiImage, &img_wifi_disabled);
    lv_obj_align(g_wifiImage, LV_ALIGN_RIGHT_MID, -50, 0);

    g_loraSignalImage = lv_image_create(g_statusBar);
    lv_image_set_src(g_loraSignalImage, &img_lora_signal);
    lv_obj_align(g_loraSignalImage, LV_ALIGN_RIGHT_MID, -82, 0);
}

void HandleStatusBarMsg(uint32_t code, void *data, uint32_t dataLen)
{
    if (code == UI_MSG_CODE_BATTERY_PERCENT) {
        uint32_t percent;

        ASSERT(data != NULL);
        ASSERT(dataLen == sizeof(percent));
        percent = *(uint32_t *)data;
        if (percent > 100) {
            percent = 100;
        }
        lv_obj_set_size(g_batteryPad, percent * 2 / 10, 10);
    } else if (code == UI_MSG_CODE_CHARGING) {
        BatteryStatus_t batteryStatus;

        ASSERT(data != NULL);
        ASSERT(dataLen == sizeof(batteryStatus));
        batteryStatus = *(BatteryStatus_t *)data;
        if (batteryStatus == BATTERY_STATUS_CHARGING) {
            lv_obj_set_style_bg_color(g_batteryPad,
                                      lv_color_make(0x11, 0xee, 0x11),
                                      LV_PART_MAIN);
            if (g_batteryPadTimer == NULL) {
                g_batteryPadTimer = lv_timer_create(BatteryPadTimerFunc, 500,
                                                    NULL);
            }
        } else {
            if (batteryStatus == BATTERY_STATUS_CHARGE_COMPLETE) {
                lv_obj_set_style_bg_color(g_batteryPad,
                                          lv_color_make(0x11, 0xee, 0x11),
                                          LV_PART_MAIN);
            } else {
                lv_obj_set_style_bg_color(g_batteryPad, lv_color_white(),
                                          LV_PART_MAIN);
            }
            if (g_batteryPadTimer != NULL) {
                lv_timer_delete(g_batteryPadTimer);
                g_batteryPadTimer = NULL;
            }
        }
    } else if (code == UI_MSG_CODE_WIFI) {
        UiMsgWifiStatus_t wifiStatus;

        ASSERT(data != NULL);
        ASSERT(dataLen == sizeof(wifiStatus));
        wifiStatus = *(UiMsgWifiStatus_t *)data;
        if (!wifiStatus.connected) {
            lv_image_set_src(g_wifiImage, &img_wifi_disabled);
        } else {
            lv_image_set_src(g_wifiImage,
                             GetWifiSignalImageByRssi(wifiStatus.rssi));
        }
    }
}

static void BatteryPadTimerFunc(lv_timer_t *timer)
{
    static uint32_t padSize = 4;

    (void)timer;
    padSize += 4;
    if (padSize > 20) {
        padSize = 4;
    }
    lv_obj_set_size(g_batteryPad, padSize, 10);
}

static const lv_image_dsc_t *GetWifiSignalImageByRssi(int8_t rssi)
{
    if (rssi >= -50) {
        return &img_wifi_signal;
    }
    if (rssi >= -70) {
        return &img_wifi_signal_weak3;
    }
    if (rssi >= -90) {
        return &img_wifi_signal_weak2;
    }
    return &img_wifi_signal_weak1;
}
