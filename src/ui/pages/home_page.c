#include "page.h"

#include <stdio.h>

#include "images_declare.h"
#include "pages_declare.h"
#include "ui_image.h"
#include "user_memory.h"
#include "user_utils.h"

typedef struct {
    lv_obj_t *imageWallpaper;
    lv_obj_t *imageTitle;
    lv_obj_t *buttonLoraChat;
    lv_obj_t *buttonMqttChat;
    lv_obj_t *buttonCamera;
    lv_obj_t *buttonSystem;
    lv_obj_t *buttonMusic;
} HomePageValues_t;

static void HomePageInit(void);
static void HomePageDeinit(void);
static void HomePageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void HomePageButtonEventHandler(lv_event_t *event);

Page_t g_homePage = {
    .init = HomePageInit,
    .deinit = HomePageDeinit,
    .msgHandler = HomePageMsgHandler,
    .fullScreen = true,
};

static void HomePageInit(void)
{
    HomePageValues_t *values = SRAM_MALLOC(sizeof(HomePageValues_t));
    lv_obj_t *label;
    bool imageReady;

    lv_obj_set_user_data(GetPageBackground(), values);

    imageReady = UiImageIsReady();
    if (imageReady) {
        values->imageWallpaper = lv_image_create(GetPageBackground());
        lv_image_set_src(values->imageWallpaper, &img_wallpaper_01);
        lv_obj_set_size(values->imageWallpaper,
                        lv_display_get_horizontal_resolution(NULL),
                        lv_display_get_vertical_resolution(NULL));
        lv_obj_align(values->imageWallpaper, LV_ALIGN_CENTER, 0, 0);

        values->imageTitle = lv_image_create(GetPageBackground());
        lv_image_set_src(values->imageTitle, &img_prism_h7_logo_dark_trans);
        lv_obj_align(values->imageTitle, LV_ALIGN_TOP_MID, 0, 48);
    } else {
        values->imageTitle = lv_label_create(GetPageBackground());
        lv_label_set_text(values->imageTitle, "image error");
        lv_obj_set_style_text_color(values->imageTitle, lv_color_hex(0xff0000), 0);
        lv_obj_align(values->imageTitle, LV_ALIGN_TOP_MID, 0, 48);
    }

    values->buttonLoraChat = lv_button_create(GetPageBackground());
    lv_obj_set_size(values->buttonLoraChat, 110, 70);
    lv_obj_align(values->buttonLoraChat, LV_ALIGN_TOP_LEFT, 35, 180);
    label = lv_label_create(values->buttonLoraChat);
    lv_label_set_text(label, "LoRa Chat");
    lv_obj_center(label);
    lv_obj_add_event_cb(values->buttonLoraChat,
                        HomePageButtonEventHandler, LV_EVENT_CLICKED, NULL);

    values->buttonMqttChat = lv_button_create(GetPageBackground());
    lv_obj_set_size(values->buttonMqttChat, 110, 70);
    lv_obj_align(values->buttonMqttChat, LV_ALIGN_TOP_RIGHT, -35, 180);
    label = lv_label_create(values->buttonMqttChat);
    lv_label_set_text(label, "MQTT Chat");
    lv_obj_center(label);
    lv_obj_add_event_cb(values->buttonMqttChat,
                        HomePageButtonEventHandler, LV_EVENT_CLICKED, NULL);

    values->buttonCamera = lv_button_create(GetPageBackground());
    lv_obj_set_size(values->buttonCamera, 110, 70);
    lv_obj_align(values->buttonCamera, LV_ALIGN_TOP_LEFT, 35, 280);
    label = lv_label_create(values->buttonCamera);
    lv_label_set_text(label, "Camera");
    lv_obj_center(label);
    lv_obj_add_event_cb(values->buttonCamera,
                        HomePageButtonEventHandler, LV_EVENT_CLICKED, NULL);

    values->buttonSystem = lv_button_create(GetPageBackground());
    lv_obj_set_size(values->buttonSystem, 110, 70);
    lv_obj_align(values->buttonSystem, LV_ALIGN_TOP_RIGHT, -35, 280);
    label = lv_label_create(values->buttonSystem);
    lv_label_set_text(label, "System");
    lv_obj_center(label);
    lv_obj_add_event_cb(values->buttonSystem,
                        HomePageButtonEventHandler, LV_EVENT_CLICKED, NULL);

    values->buttonMusic = lv_button_create(GetPageBackground());
    lv_obj_set_size(values->buttonMusic, 110, 70);
    lv_obj_align(values->buttonMusic, LV_ALIGN_TOP_MID, 0, 365);
    label = lv_label_create(values->buttonMusic);
    lv_label_set_text(label, "Music");
    lv_obj_center(label);
    lv_obj_add_event_cb(values->buttonMusic,
                        HomePageButtonEventHandler, LV_EVENT_CLICKED, NULL);
}

static void HomePageDeinit(void)
{
    HomePageValues_t *values = lv_obj_get_user_data(GetPageBackground());

    SRAM_FREE(values);
}

static void HomePageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(code);
    UNUSED(data);
    UNUSED(dataLen);
}

static void HomePageButtonEventHandler(lv_event_t *event)
{
    HomePageValues_t *values;
    lv_obj_t *button;

    if (lv_event_get_code(event) != LV_EVENT_CLICKED) {
        return;
    }

    button = lv_event_get_target(event);
    values = lv_obj_get_user_data(GetPageBackground());
    if (button == values->buttonLoraChat) {
        printf("lora chat button pressed\n");
        EnterNewPage(&g_loraChatPage);
    } else if (button == values->buttonMqttChat) {
        printf("mqtt chat button pressed\n");
        EnterNewPage(&g_mqttChatPage);
    } else if (button == values->buttonCamera) {
        printf("camera button pressed\n");
        EnterNewPage(&g_cameraPage);
    } else if (button == values->buttonSystem) {
        printf("system button pressed\n");
        EnterNewPage(&g_systemPage);
    } else if (button == values->buttonMusic) {
        printf("music button pressed\n");
        EnterNewPage(&g_musicPage);
    }
}
