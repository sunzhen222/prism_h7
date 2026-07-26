#include "page.h"

#include <stdio.h>
#include <string.h>

#include "device_settings.h"
#include "images_declare.h"
#include "pages_declare.h"
#include "ui_font.h"
#include "ui_image.h"
#include "user_memory.h"
#include "user_utils.h"

typedef enum {
    HOME_APP_LORA_CHAT = 0,
    HOME_APP_MQTT_CHAT,
    HOME_APP_CAMERA,
    HOME_APP_SYSTEM,
    HOME_APP_MUSIC,
    HOME_APP_GALLERY,
    HOME_APP_RECORDER,
    HOME_APP_SCANNER,
    HOME_APP_SOUND_METER,
    HOME_APP_COUNT,
} HomeApp_t;

typedef struct {
    lv_obj_t *buttons[HOME_APP_COUNT];
} HomePageValues_t;

typedef struct {
    int32_t xOffset;
    int32_t yOffset;
    uint32_t scale;
} HomeIconLayout_t;

static void HomePageInit(void);
static void HomePageDeinit(void);
static void HomePageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void HomePageButtonEventHandler(lv_event_t *event);
static void CreateHomeTitle(DeviceTheme_t theme);
static void CreateHomeApps(HomePageValues_t *values, DeviceTheme_t theme);
static void RunHomeApp(HomeApp_t app);

static const char *g_homeAppLabels[HOME_APP_COUNT] = {
    "LoRa Chat",
    "MQTT Chat",
    "Camera",
    "System",
    "Music",
    "Gallery",
    "Recorder",
    "Scanner",
    "Sound Meter",
};

static const lv_image_dsc_t *g_homeAppImages[DEVICE_THEME_COUNT][HOME_APP_COUNT] = {
    {
        &img_home_aurora_lora_chat,
        &img_home_aurora_mqtt_chat,
        &img_home_aurora_camera,
        &img_home_aurora_system,
        &img_home_aurora_music,
        &img_home_aurora_gallery,
        &img_home_aurora_recorder,
        &img_home_aurora_scanner,
        &img_home_aurora_sound_meter,
    },
    {
        &img_home_pearl_lora_chat,
        &img_home_pearl_mqtt_chat,
        &img_home_pearl_camera,
        &img_home_pearl_system,
        &img_home_pearl_music,
        &img_home_pearl_gallery,
        &img_home_pearl_recorder,
        &img_home_pearl_scanner,
        &img_home_pearl_sound_meter,
    },
};

static const lv_image_dsc_t *g_homeWallpapers[DEVICE_THEME_COUNT] = {
    &img_home_aurora_wallpaper,
    &img_home_pearl_wallpaper,
};

static const HomeIconLayout_t g_homeIconLayouts[DEVICE_THEME_COUNT][HOME_APP_COUNT] = {
    {
        {0, 0, 256},
        {1, 0, 256},
        {9, -6, 256},
        {-9, 2, 256},
        {-1, 2, 256},
        {9, 2, 256},
        {-9, 10, 256},
        {-1, 10, 256},
        {9, 10, 256},
    },
    {
        {-5, -6, 256},
        {0, -6, 256},
        {5, -6, 256},
        {-4, 0, 256},
        {0, 0, 256},
        {5, 0, 256},
        {-4, 7, 256},
        {0, 7, 256},
        {5, 6, 256},
    },
};

Page_t g_homePage = {
    .init = HomePageInit,
    .deinit = HomePageDeinit,
    .msgHandler = HomePageMsgHandler,
    .fullScreen = true,
};

static void HomePageInit(void)
{
    HomePageValues_t *values = SRAM_MALLOC(sizeof(HomePageValues_t));
    DeviceTheme_t theme = DeviceSettingsGetTheme();
    lv_obj_t *wallpaper;
    lv_obj_t *errorLabel;
    bool imageReady;

    memset(values, 0, sizeof(HomePageValues_t));
    lv_obj_set_user_data(GetPageBackground(), values);
    lv_obj_set_style_border_width(GetPageBackground(), 0, 0);
    lv_obj_set_style_pad_all(GetPageBackground(), 0, 0);

    if (theme >= DEVICE_THEME_COUNT) {
        theme = DEVICE_THEME_AURORA_GLASS;
    }

    imageReady = UiImageIsReady();
    if (imageReady) {
        wallpaper = lv_image_create(GetPageBackground());
        lv_image_set_src(wallpaper, g_homeWallpapers[theme]);
        lv_obj_set_size(wallpaper, lv_display_get_horizontal_resolution(NULL), lv_display_get_vertical_resolution(NULL));
        lv_obj_align(wallpaper, LV_ALIGN_CENTER, 0, 0);

        CreateHomeTitle(theme);
        CreateHomeApps(values, theme);
    } else {
        errorLabel = lv_label_create(GetPageBackground());
        lv_label_set_text(errorLabel, "image error");
        lv_obj_set_style_text_color(errorLabel, lv_color_hex(0xff0000), 0);
        lv_obj_set_style_text_font(errorLabel, UiFontGetDefault(), 0);
        lv_obj_center(errorLabel);
    }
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
    lv_event_code_t eventCode;
    lv_obj_t *button;

    eventCode = lv_event_get_code(event);
    if (eventCode != LV_EVENT_CLICKED) {
        return;
    }

    button = lv_event_get_target(event);
    values = lv_obj_get_user_data(GetPageBackground());
    for (HomeApp_t app = HOME_APP_LORA_CHAT; app < HOME_APP_COUNT; app++) {
        if (button == values->buttons[app]) {
            RunHomeApp(app);
            return;
        }
    }
}

static void CreateHomeTitle(DeviceTheme_t theme)
{
    lv_obj_t *title = lv_image_create(GetPageBackground());

    lv_image_set_src(title, &img_prism_h7_logo_dark_trans);
    if (theme == DEVICE_THEME_PEARL_LIQUID_GLASS) {
        lv_obj_set_style_image_recolor(title, lv_color_hex(0x18202a), 0);
        lv_obj_set_style_image_recolor_opa(title, LV_OPA_COVER, 0);
    }
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 46);
}

static void CreateHomeApps(HomePageValues_t *values, DeviceTheme_t theme)
{
    static const int32_t columnPositions[] = {56, 160, 264};
    static const int32_t rowPositions[] = {108, 218, 328};
    const HomeIconLayout_t *layout;
    lv_obj_t *label;
    uint32_t row;
    uint32_t column;

    for (HomeApp_t app = HOME_APP_LORA_CHAT; app < HOME_APP_COUNT; app++) {
        row = app / 3;
        column = app % 3;
        layout = &g_homeIconLayouts[theme][app];
        values->buttons[app] = lv_image_create(GetPageBackground());
        lv_image_set_src(values->buttons[app], g_homeAppImages[theme][app]);
        lv_image_set_scale(values->buttons[app], layout->scale);
        lv_obj_align(values->buttons[app], LV_ALIGN_TOP_LEFT, columnPositions[column] - 48 + layout->xOffset, rowPositions[row] + layout->yOffset);
        lv_obj_add_flag(values->buttons[app], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_transform_scale_x(values->buttons[app], 224, LV_STATE_PRESSED);
        lv_obj_set_style_transform_scale_y(values->buttons[app], 224, LV_STATE_PRESSED);
        lv_obj_set_style_opa(values->buttons[app], 210, LV_STATE_PRESSED);
        lv_obj_add_event_cb(values->buttons[app], HomePageButtonEventHandler, LV_EVENT_CLICKED, NULL);

        label = lv_label_create(GetPageBackground());
        lv_label_set_text(label, g_homeAppLabels[app]);
        lv_obj_set_style_text_font(label, UiFontGetDefault(), 0);
        if (theme == DEVICE_THEME_AURORA_GLASS) {
            lv_obj_set_style_text_color(label, lv_color_white(), 0);
        } else {
            lv_obj_set_style_text_color(label, lv_color_hex(0x101820), 0);
        }
        lv_obj_align_to(label, values->buttons[app], LV_ALIGN_OUT_BOTTOM_MID, 0, -4);
    }
}

static void RunHomeApp(HomeApp_t app)
{
    switch (app) {
    case HOME_APP_LORA_CHAT:
        printf("lora chat button pressed\n");
        EnterNewPage(&g_loraChatPage);
        break;
    case HOME_APP_MQTT_CHAT:
        printf("mqtt chat button pressed\n");
        EnterNewPage(&g_mqttChatPage);
        break;
    case HOME_APP_CAMERA:
        printf("camera button pressed\n");
        EnterNewPage(&g_cameraPage);
        break;
    case HOME_APP_SYSTEM:
        printf("system button pressed\n");
        EnterNewPage(&g_systemPage);
        break;
    case HOME_APP_MUSIC:
        printf("music button pressed\n");
        EnterNewPage(&g_musicPage);
        break;
    case HOME_APP_GALLERY:
        printf("gallery button pressed\n");
        break;
    case HOME_APP_RECORDER:
        printf("recorder button pressed\n");
        break;
    case HOME_APP_SCANNER:
        printf("scanner button pressed\n");
        break;
    case HOME_APP_SOUND_METER:
        printf("sound meter button pressed\n");
        break;
    default:
        break;
    }
}
