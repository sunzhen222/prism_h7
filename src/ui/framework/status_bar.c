#include "status_bar.h"

#include "images_declare.h"
#include "lvgl.h"
#include "ui_msg.h"
#include "user_assert.h"

static const lv_image_dsc_t *GetWifiSignalImageByRssi(int8_t rssi);

static lv_obj_t *g_statusBar;
static lv_obj_t *g_wifiImage;
static lv_obj_t *g_loraSignalImage;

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

    g_wifiImage = lv_image_create(g_statusBar);
    lv_image_set_src(g_wifiImage, &img_wifi_disabled);
    lv_obj_align(g_wifiImage, LV_ALIGN_RIGHT_MID, -18, 0);

    g_loraSignalImage = lv_image_create(g_statusBar);
    lv_image_set_src(g_loraSignalImage, &img_lora_signal);
    lv_obj_align(g_loraSignalImage, LV_ALIGN_RIGHT_MID, -50, 0);
}

void HandleStatusBarMsg(uint32_t code, void *data, uint32_t dataLen)
{
    UiMsgWifiStatus_t wifiStatus;

    if (code != UI_MSG_CODE_WIFI) {
        return;
    }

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
