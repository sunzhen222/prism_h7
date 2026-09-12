#include "page.h"

#include <stdio.h>
#include <string.h>

#include "device_settings.h"
#include "images_declare.h"
#include "pages_declare.h"
#include "tile_dots.h"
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
    HOME_APP_EXT_DISPLAY,
    HOME_APP_BASE64,
    HOME_APP_SELF_TEST,
    HOME_APP_COUNT,
} HomeApp_t;

#define HOME_APPS_PER_TILE      9
#define HOME_TILE_COUNT         ((HOME_APP_COUNT + HOME_APPS_PER_TILE - 1) / HOME_APPS_PER_TILE)

typedef struct {
    lv_obj_t *tileView;
    lv_obj_t *tiles[HOME_TILE_COUNT];
    lv_obj_t *tileDots;
    lv_obj_t *buttons[HOME_APP_COUNT];
} HomePageValues_t;

static void HomePageInit(void);
static void HomePageDeinit(void);
static void HomePageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void HomePageButtonEventHandler(lv_event_t *event);
static void HomePageTileEventHandler(lv_event_t *event);
static void CreateHomeBackground(DeviceTheme_t theme);
static void CreateHomeTiles(HomePageValues_t *values);
static void CreateHomeTitle(lv_obj_t *parent, DeviceTheme_t theme);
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
    "Ext Display",
    "Base64",
    "Self Test",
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
        &img_home_aurora_ext_display,
        &img_home_aurora_base64,
        &img_home_aurora_system,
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
        &img_home_pearl_ext_display,
        &img_home_pearl_base64,
        &img_home_pearl_system,
    },
};

static const lv_image_dsc_t *g_homeWallpapers[DEVICE_THEME_COUNT] = {
    &img_home_aurora_wallpaper,
    &img_home_pearl_wallpaper,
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
        CreateHomeBackground(theme);
        CreateHomeTiles(values);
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

    if (values->tileDots != NULL) {
        DestroyTileDots(values->tileDots);
    }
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

static void HomePageTileEventHandler(lv_event_t *event)
{
    HomePageValues_t *values = lv_event_get_user_data(event);
    lv_obj_t *activeTile;

    activeTile = lv_tileview_get_tile_active(values->tileView);
    for (uint32_t tileIndex = 0; tileIndex < HOME_TILE_COUNT; tileIndex++) {
        if (activeTile == values->tiles[tileIndex]) {
            SetTileDots(values->tileDots, tileIndex);
            break;
        }
    }
}

static void CreateHomeBackground(DeviceTheme_t theme)
{
    lv_obj_t *wallpaper;

    wallpaper = lv_image_create(GetPageBackground());
    lv_image_set_src(wallpaper, g_homeWallpapers[theme]);
    lv_obj_set_size(wallpaper, lv_pct(100), lv_pct(100));
    lv_obj_align(wallpaper, LV_ALIGN_CENTER, 0, 0);
    CreateHomeTitle(GetPageBackground(), theme);
}

static void CreateHomeTiles(HomePageValues_t *values)
{
    lv_dir_t direction;

    values->tileView = lv_tileview_create(GetPageBackground());
    lv_obj_set_size(values->tileView, lv_pct(100), lv_pct(100));
    lv_obj_align(values->tileView, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_opa(values->tileView, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(values->tileView, 0, 0);
    lv_obj_set_style_pad_all(values->tileView, 0, 0);
    lv_obj_set_scrollbar_mode(values->tileView, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(values->tileView, HomePageTileEventHandler, LV_EVENT_VALUE_CHANGED, values);

    for (uint32_t tileIndex = 0; tileIndex < HOME_TILE_COUNT; tileIndex++) {
        if (tileIndex == 0) {
            direction = LV_DIR_RIGHT;
        } else if (tileIndex == HOME_TILE_COUNT - 1) {
            direction = LV_DIR_LEFT;
        } else {
            direction = LV_DIR_HOR;
        }

        values->tiles[tileIndex] = lv_tileview_add_tile(values->tileView, tileIndex, 0, direction);
        lv_obj_set_style_bg_opa(values->tiles[tileIndex], LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(values->tiles[tileIndex], 0, 0);
        lv_obj_set_style_pad_all(values->tiles[tileIndex], 0, 0);
        lv_obj_set_scrollbar_mode(values->tiles[tileIndex], LV_SCROLLBAR_MODE_OFF);
        lv_obj_remove_flag(values->tiles[tileIndex], LV_OBJ_FLAG_SCROLLABLE);
    }

    values->tileDots = CreateTileDots(GetPageBackground(), HOME_TILE_COUNT);
    lv_obj_set_style_bg_opa(values->tileDots, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(values->tileDots, 0, 0);
    lv_obj_set_style_pad_all(values->tileDots, 0, 0);
    lv_obj_align(values->tileDots, LV_ALIGN_BOTTOM_MID, 0, -10);
}

static void CreateHomeTitle(lv_obj_t *parent, DeviceTheme_t theme)
{
    lv_obj_t *title = lv_image_create(parent);
    switch (theme) {
    case DEVICE_THEME_AURORA_GLASS:
        lv_image_set_src(title, &img_prism_h7_logo_dark_trans);
        break;
    case DEVICE_THEME_PEARL_LIQUID_GLASS:
        lv_image_set_src(title, &img_prism_h7_logo_light_trans);
        break;
    default:
        break;
    }
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 46);
}

static void CreateHomeApps(HomePageValues_t *values, DeviceTheme_t theme)
{
    static const int32_t columnPositions[] = {24, 124, 224};
    static const int32_t rowPositions[] = {124, 234, 344};
    lv_obj_t *label;
    uint32_t positionIndex;
    uint32_t row;
    uint32_t column;
    uint32_t tileIndex;

    for (HomeApp_t app = HOME_APP_LORA_CHAT; app < HOME_APP_COUNT; app++) {
        tileIndex = app / HOME_APPS_PER_TILE;
        positionIndex = app % HOME_APPS_PER_TILE;
        row = positionIndex / 3;
        column = positionIndex % 3;
        values->buttons[app] = lv_image_create(values->tiles[tileIndex]);
        lv_image_set_src(values->buttons[app], g_homeAppImages[theme][app]);
        lv_obj_align(values->buttons[app], LV_ALIGN_TOP_LEFT, columnPositions[column], rowPositions[row]);
        lv_obj_add_flag(values->buttons[app], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_opa(values->buttons[app], LV_OPA_50, LV_STATE_PRESSED);
        lv_obj_add_event_cb(values->buttons[app], HomePageButtonEventHandler, LV_EVENT_CLICKED, NULL);

        label = lv_label_create(values->tiles[tileIndex]);
        lv_label_set_text(label, g_homeAppLabels[app]);
        lv_obj_set_style_text_font(label, UiFontGetDefault(), 0);
        if (theme == DEVICE_THEME_AURORA_GLASS) {
            lv_obj_set_style_text_color(label, lv_color_white(), 0);
        } else {
            lv_obj_set_style_text_color(label, lv_color_hex(0x101820), 0);
        }
        lv_obj_align_to(label, values->buttons[app], LV_ALIGN_OUT_BOTTOM_MID, 0, 5);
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
        EnterNewPage(&g_galleryPage);
        break;
    case HOME_APP_RECORDER:
        printf("recorder button pressed\n");
        EnterNewPage(&g_recorderPage);
        break;
    case HOME_APP_SCANNER:
        printf("scanner button pressed\n");
        EnterNewPage(&g_scannerPage);
        break;
    case HOME_APP_SOUND_METER:
        printf("sound meter button pressed\n");
        EnterNewPage(&g_soundMeterPage);
        break;
    case HOME_APP_EXT_DISPLAY:
        printf("ext display button pressed\n");
        EnterNewPage(&g_extDisplayPage);
        break;
    case HOME_APP_SELF_TEST:
        EnterNewPage(&g_selfTestPage);
        break;
    case HOME_APP_BASE64:
        EnterNewPage(&g_base64Page);
        break;
    default:
        break;
    }
}
