#include "page.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "confirm_win.h"
#include "device_settings.h"
#include "images_declare.h"
#include "navigation_bar.h"
#include "status_bar.h"
#include "user_memory.h"
#include "user_utils.h"
#ifndef SIMULATOR
#include "sound_meter_task.h"
#endif

#define SOUND_METER_TIMER_PERIOD_MS    120
#define SOUND_METER_HISTORY_COUNT      48
#define SOUND_METER_LEVEL_BAR_COUNT    30
#define SOUND_METER_NORMAL_LIMIT       850
#define SOUND_METER_HIGH_LIMIT         1000
#define SOUND_METER_CYAN_COLOR         0x42d9c8
#define SOUND_METER_ORANGE_COLOR       0xffa23a
#define SOUND_METER_DANGER_COLOR       0xff4f70
#define SOUND_METER_PURPLE_COLOR       0x7b61ff
#define SOUND_METER_TEXT_COLOR         0xf7f4ff
#define SOUND_METER_MUTED_TEXT_COLOR   0x928ba8
#define SOUND_METER_SURFACE_COLOR      0x171421
#define SOUND_METER_SURFACE_LIGHT      0x24203a
#define SOUND_METER_BORDER_COLOR       0x392e54

typedef struct {
    lv_obj_t *stateDot;
    lv_obj_t *stateLabel;
    lv_obj_t *valueLabel;
    lv_obj_t *unitLabel;
    lv_obj_t *calibrationLabel;
    lv_obj_t *levelBar;
    lv_obj_t *trend;
    lv_obj_t *minValueLabel;
    lv_obj_t *maxValueLabel;
    lv_obj_t *leqValueLabel;
    lv_obj_t *frequencyButtons[3];
    lv_obj_t *timeButtons[2];
    lv_obj_t *centerButton;
    lv_obj_t *centerInner;
    lv_obj_t *centerIcon;
    lv_obj_t *centerCaption;
    lv_timer_t *timer;
    int16_t history[SOUND_METER_HISTORY_COUNT];
    int16_t currentLevel;
    int16_t minLevel;
    int16_t maxLevel;
    int16_t leqLevel;
    int16_t calibration;
    int32_t levelSum;
    uint32_t sampleCount;
    uint16_t samplePhase;
    uint8_t frequencyWeighting;
    uint8_t timeWeighting;
    uint32_t backendSequence;
    bool running;
    bool readingReady;
    bool measurementError;
    bool calibrationChanged;
} SoundMeterPageValues_t;

static void SoundMeterPageInit(void);
static void SoundMeterPageDeinit(void);
static void SoundMeterPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void CreateSoundMeterNavigationBar(void);
static void CreateSoundMeterContent(SoundMeterPageValues_t *values);
static lv_obj_t *CreateCard(lv_obj_t *parent, int32_t y, int32_t height);
static lv_obj_t *CreateSegmentGroup(lv_obj_t *parent, int32_t x, int32_t width, const char *const labels[], uint32_t count, lv_obj_t *buttons[], lv_event_cb_t eventHandler, SoundMeterPageValues_t *values);
static void CreateStatistics(SoundMeterPageValues_t *values, lv_obj_t *parent);
static void CreateControls(SoundMeterPageValues_t *values, lv_obj_t *parent);
static lv_obj_t *CreateSideButton(lv_obj_t *parent, int32_t x, const char *symbol, const char *caption, lv_event_cb_t eventHandler, SoundMeterPageValues_t *values);
static void UpdateSoundMeterDisplay(SoundMeterPageValues_t *values);
static void UpdateWeightingDisplay(SoundMeterPageValues_t *values);
static void UpdateRunningControl(SoundMeterPageValues_t *values);
#ifdef SIMULATOR
static void AddSoundMeterSample(SoundMeterPageValues_t *values);
static int16_t GenerateSoundMeterSample(SoundMeterPageValues_t *values);
#else
static void UpdateEmbeddedSoundMeter(SoundMeterPageValues_t *values);
#endif
static void ResetSoundMeterStatistics(SoundMeterPageValues_t *values);
static lv_color_t GetLevelColor(int16_t level);
static void SoundMeterBackButtonEventHandler(lv_event_t *event);
static void FrequencyButtonEventHandler(lv_event_t *event);
static void TimeButtonEventHandler(lv_event_t *event);
static void CenterButtonEventHandler(lv_event_t *event);
static void ResetButtonEventHandler(lv_event_t *event);
static void CalibrationButtonEventHandler(lv_event_t *event);
static void CalibrationConfirmEventHandler(lv_event_t *event);
static void SoundMeterTimerHandler(lv_timer_t *timer);
static void LevelBarDrawHandler(lv_event_t *event);
static void TrendDrawHandler(lv_event_t *event);

Page_t g_soundMeterPage = {
    .init = SoundMeterPageInit,
    .deinit = SoundMeterPageDeinit,
    .msgHandler = SoundMeterPageMsgHandler,
    .fullScreen = false,
};

static void SoundMeterPageInit(void)
{
    SoundMeterPageValues_t *values;
    lv_obj_t *background;

    values = SRAM_MALLOC(sizeof(SoundMeterPageValues_t));
    memset(values, 0, sizeof(SoundMeterPageValues_t));
    values->calibration = (int16_t)DeviceSettingsGetSoundMeterCalibration();
    values->frequencyWeighting = 0;
    values->timeWeighting = 0;
#ifdef SIMULATOR
    values->running = true;
    values->readingReady = true;
    values->currentLevel = 624;
#else
    values->running = SoundMeterStart(SOUND_METER_FREQUENCY_A, SOUND_METER_TIME_FAST, values->calibration);
#endif
    background = GetPageBackground();
    lv_obj_set_user_data(background, values);
    lv_obj_set_style_bg_color(background, lv_color_black(), 0);
    lv_obj_set_style_border_width(background, 0, 0);
    lv_obj_set_style_pad_all(background, 0, 0);

    ResetSoundMeterStatistics(values);
    CreateSoundMeterNavigationBar();
    CreateSoundMeterContent(values);
    UpdateWeightingDisplay(values);
    UpdateRunningControl(values);
    UpdateSoundMeterDisplay(values);
    values->timer = lv_timer_create(SoundMeterTimerHandler, SOUND_METER_TIMER_PERIOD_MS, values);
}

static void SoundMeterPageDeinit(void)
{
    SoundMeterPageValues_t *values;

    values = lv_obj_get_user_data(GetPageBackground());
#ifndef SIMULATOR
    SoundMeterStop();
#endif
    if (values->calibrationChanged) {
        DeviceSettingsSetSoundMeterCalibration(values->calibration);
        SaveDeviceSettings();
    }
    if (values->timer != NULL) {
        lv_timer_delete(values->timer);
    }
    SRAM_FREE(values);
}

static void SoundMeterPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(code);
    UNUSED(data);
    UNUSED(dataLen);
}

static void CreateSoundMeterNavigationBar(void)
{
    NavigationBar_t navigationBar = {
        .leftImgSrc = &img_back,
        .leftBtnCb = SoundMeterBackButtonEventHandler,
        .rightImgSrc = NULL,
        .rightBtnCb = NULL,
        .middleText = "Sound Meter",
        .rightButton = NULL,
    };
    lv_obj_t *navigationBackground;

    CreateNavigationBar(&navigationBar);
    navigationBackground = lv_obj_get_child(GetPageBackground(), 0);
    lv_obj_set_style_bg_color(navigationBackground, lv_color_black(), 0);
    lv_obj_set_style_border_width(navigationBackground, 0, 0);
    lv_obj_set_style_radius(navigationBackground, 0, 0);
    lv_obj_set_style_pad_all(navigationBackground, 0, 0);
}

static void CreateSoundMeterContent(SoundMeterPageValues_t *values)
{
    static const char *frequencyLabels[] = {"A", "C", "Z"};
    static const char *timeLabels[] = {"FAST", "SLOW"};
    lv_obj_t *content;
    lv_obj_t *heroCard;
    lv_obj_t *trendCard;
    lv_obj_t *label;

    content = lv_obj_create(GetPageBackground());
    lv_obj_remove_style_all(content);
    lv_obj_set_size(content, lv_pct(100), lv_display_get_vertical_resolution(NULL) - STATUS_BAR_HEIGHT - NAVIGATION_BAR_HEIGHT);
    lv_obj_align(content, LV_ALIGN_TOP_LEFT, 0, NAVIGATION_BAR_HEIGHT);
    lv_obj_set_style_bg_color(content, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_COVER, 0);
    lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE);

    heroCard = CreateCard(content, 6, 112);
    lv_obj_set_style_bg_grad_color(heroCard, lv_color_hex(0x24183d), 0);
    lv_obj_set_style_bg_grad_dir(heroCard, LV_GRAD_DIR_HOR, 0);

    values->stateDot = lv_obj_create(heroCard);
    lv_obj_set_size(values->stateDot, 7, 7);
    lv_obj_align(values->stateDot, LV_ALIGN_TOP_LEFT, 14, 12);
    lv_obj_set_style_radius(values->stateDot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(values->stateDot, 0, 0);
    lv_obj_remove_flag(values->stateDot, LV_OBJ_FLAG_SCROLLABLE);

    values->stateLabel = lv_label_create(heroCard);
    lv_label_set_text(values->stateLabel, "LIVE");
    lv_obj_set_style_text_color(values->stateLabel, lv_color_hex(SOUND_METER_CYAN_COLOR), 0);
    lv_obj_align(values->stateLabel, LV_ALIGN_TOP_LEFT, 27, 8);

    values->calibrationLabel = lv_label_create(heroCard);
    lv_label_set_text(values->calibrationLabel, "CAL +0.0");
    lv_obj_set_style_text_color(values->calibrationLabel, lv_color_hex(SOUND_METER_MUTED_TEXT_COLOR), 0);
    lv_obj_align(values->calibrationLabel, LV_ALIGN_TOP_RIGHT, -13, 8);

    values->valueLabel = lv_label_create(heroCard);
    lv_label_set_text(values->valueLabel, "62.4");
    lv_obj_set_style_text_font(values->valueLabel, &lv_font_montserrat_32, 0);
    lv_obj_set_style_text_color(values->valueLabel, lv_color_hex(SOUND_METER_CYAN_COLOR), 0);
    lv_obj_align(values->valueLabel, LV_ALIGN_TOP_MID, -18, 29);

    values->unitLabel = lv_label_create(heroCard);
    lv_label_set_text(values->unitLabel, "dBA");
    lv_obj_set_style_text_color(values->unitLabel, lv_color_hex(SOUND_METER_TEXT_COLOR), 0);
    lv_obj_align_to(values->unitLabel, values->valueLabel, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -3);

    values->levelBar = lv_obj_create(heroCard);
    lv_obj_remove_style_all(values->levelBar);
    lv_obj_set_size(values->levelBar, 252, 16);
    lv_obj_align(values->levelBar, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_remove_flag(values->levelBar, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(values->levelBar, LevelBarDrawHandler, LV_EVENT_DRAW_MAIN, values);

    CreateSegmentGroup(content, 20, 160, frequencyLabels, 3, values->frequencyButtons, FrequencyButtonEventHandler, values);
    CreateSegmentGroup(content, 188, 112, timeLabels, 2, values->timeButtons, TimeButtonEventHandler, values);

    trendCard = CreateCard(content, 160, 88);
    label = lv_label_create(trendCard);
    lv_label_set_text(label, "LAST 5 SECONDS");
    lv_obj_set_style_text_color(label, lv_color_hex(SOUND_METER_MUTED_TEXT_COLOR), 0);
    lv_obj_align(label, LV_ALIGN_TOP_LEFT, 12, 7);

    label = lv_label_create(trendCard);
    lv_label_set_text(label, "110");
    lv_obj_set_style_text_color(label, lv_color_hex(0x6f6882), 0);
    lv_obj_align(label, LV_ALIGN_TOP_RIGHT, -10, 7);

    values->trend = lv_obj_create(trendCard);
    lv_obj_remove_style_all(values->trend);
    lv_obj_set_size(values->trend, 252, 56);
    lv_obj_align(values->trend, LV_ALIGN_BOTTOM_MID, 0, -4);
    lv_obj_remove_flag(values->trend, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(values->trend, TrendDrawHandler, LV_EVENT_DRAW_MAIN, values);

    CreateStatistics(values, content);
    CreateControls(values, content);
}

static lv_obj_t *CreateCard(lv_obj_t *parent, int32_t y, int32_t height)
{
    lv_obj_t *card;

    card = lv_obj_create(parent);
    lv_obj_set_size(card, 280, height);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_radius(card, 16, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(SOUND_METER_SURFACE_COLOR), 0);
    lv_obj_set_style_bg_grad_color(card, lv_color_hex(0x21182f), 0);
    lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(SOUND_METER_BORDER_COLOR), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    return card;
}

static lv_obj_t *CreateSegmentGroup(lv_obj_t *parent, int32_t x, int32_t width, const char *const labels[], uint32_t count, lv_obj_t *buttons[], lv_event_cb_t eventHandler, SoundMeterPageValues_t *values)
{
    lv_obj_t *group;
    lv_obj_t *label;
    int32_t buttonWidth;

    group = lv_obj_create(parent);
    lv_obj_set_size(group, width, 32);
    lv_obj_align(group, LV_ALIGN_TOP_LEFT, x, 124);
    lv_obj_set_style_radius(group, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(group, lv_color_hex(SOUND_METER_SURFACE_COLOR), 0);
    lv_obj_set_style_border_color(group, lv_color_hex(SOUND_METER_BORDER_COLOR), 0);
    lv_obj_set_style_border_width(group, 1, 0);
    lv_obj_set_style_pad_all(group, 3, 0);
    lv_obj_remove_flag(group, LV_OBJ_FLAG_SCROLLABLE);

    buttonWidth = (width - 6) / (int32_t)count;
    for (uint32_t index = 0; index < count; index++) {
        buttons[index] = lv_button_create(group);
        lv_obj_set_size(buttons[index], buttonWidth, 24);
        lv_obj_align(buttons[index], LV_ALIGN_LEFT_MID, (int32_t)index * buttonWidth, 0);
        lv_obj_set_style_radius(buttons[index], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(buttons[index], LV_OPA_TRANSP, 0);
        lv_obj_set_style_shadow_width(buttons[index], 0, 0);
        lv_obj_add_event_cb(buttons[index], eventHandler, LV_EVENT_CLICKED, values);

        label = lv_label_create(buttons[index]);
        lv_label_set_text(label, labels[index]);
        lv_obj_set_style_text_color(label, lv_color_hex(SOUND_METER_MUTED_TEXT_COLOR), 0);
        lv_obj_center(label);
    }
    return group;
}

static void CreateStatistics(SoundMeterPageValues_t *values, lv_obj_t *parent)
{
    static const char *labels[] = {"MIN", "MAX", "LEQ"};
    lv_obj_t **valueLabels[] = {&values->minValueLabel, &values->maxValueLabel, &values->leqValueLabel};
    lv_obj_t *card;
    lv_obj_t *label;

    for (uint32_t index = 0; index < 3; index++) {
        card = lv_obj_create(parent);
        lv_obj_set_size(card, 88, 52);
        lv_obj_align(card, LV_ALIGN_TOP_LEFT, 20 + (int32_t)index * 96, 254);
        lv_obj_set_style_radius(card, 12, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(SOUND_METER_SURFACE_COLOR), 0);
        lv_obj_set_style_bg_grad_color(card, lv_color_hex(0x21182f), 0);
        lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_HOR, 0);
        lv_obj_set_style_border_color(card, lv_color_hex(SOUND_METER_BORDER_COLOR), 0);
        lv_obj_set_style_border_width(card, 1, 0);
        lv_obj_set_style_pad_all(card, 0, 0);
        lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

        label = lv_label_create(card);
        lv_label_set_text(label, labels[index]);
        lv_obj_set_style_text_color(label, lv_color_hex(SOUND_METER_MUTED_TEXT_COLOR), 0);
        lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 5);

        *valueLabels[index] = lv_label_create(card);
        lv_label_set_text(*valueLabels[index], "62.4");
        lv_obj_set_style_text_color(*valueLabels[index], lv_color_hex(SOUND_METER_TEXT_COLOR), 0);
        lv_obj_align(*valueLabels[index], LV_ALIGN_BOTTOM_MID, 0, -6);
    }
}

static void CreateControls(SoundMeterPageValues_t *values, lv_obj_t *parent)
{
    CreateSideButton(parent, -96, LV_SYMBOL_REFRESH, "Reset", ResetButtonEventHandler, values);
    CreateSideButton(parent, 96, LV_SYMBOL_SETTINGS, "Cal 94 dB", CalibrationButtonEventHandler, values);

    values->centerButton = lv_button_create(parent);
    lv_obj_set_size(values->centerButton, 76, 76);
    lv_obj_align(values->centerButton, LV_ALIGN_TOP_MID, 0, 318);
    lv_obj_set_style_radius(values->centerButton, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(values->centerButton, lv_color_hex(0x171321), 0);
    lv_obj_set_style_border_color(values->centerButton, lv_color_hex(SOUND_METER_DANGER_COLOR), 0);
    lv_obj_set_style_border_width(values->centerButton, 2, 0);
    lv_obj_set_style_shadow_width(values->centerButton, 16, 0);
    lv_obj_set_style_shadow_color(values->centerButton, lv_color_hex(SOUND_METER_DANGER_COLOR), 0);
    lv_obj_set_style_shadow_opa(values->centerButton, LV_OPA_20, 0);
    lv_obj_add_event_cb(values->centerButton, CenterButtonEventHandler, LV_EVENT_CLICKED, values);

    values->centerInner = lv_obj_create(values->centerButton);
    lv_obj_set_size(values->centerInner, 56, 56);
    lv_obj_set_style_radius(values->centerInner, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(values->centerInner, lv_color_hex(SOUND_METER_DANGER_COLOR), 0);
    lv_obj_set_style_border_width(values->centerInner, 0, 0);
    lv_obj_set_style_pad_all(values->centerInner, 0, 0);
    lv_obj_center(values->centerInner);
    lv_obj_remove_flag(values->centerInner, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    values->centerIcon = lv_label_create(values->centerInner);
    lv_label_set_text(values->centerIcon, LV_SYMBOL_PAUSE);
    lv_obj_set_style_text_color(values->centerIcon, lv_color_white(), 0);
    lv_obj_center(values->centerIcon);

    values->centerCaption = lv_label_create(parent);
    lv_label_set_text(values->centerCaption, "Pause");
    lv_obj_set_style_text_color(values->centerCaption, lv_color_hex(SOUND_METER_MUTED_TEXT_COLOR), 0);
    lv_obj_align(values->centerCaption, LV_ALIGN_TOP_MID, 0, 397);
}

static lv_obj_t *CreateSideButton(lv_obj_t *parent, int32_t x, const char *symbol, const char *caption, lv_event_cb_t eventHandler, SoundMeterPageValues_t *values)
{
    lv_obj_t *button;
    lv_obj_t *label;

    button = lv_button_create(parent);
    lv_obj_set_size(button, 48, 48);
    lv_obj_align(button, LV_ALIGN_TOP_MID, x, 333);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(SOUND_METER_SURFACE_LIGHT), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x3a3153), LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_add_event_cb(button, eventHandler, LV_EVENT_CLICKED, values);

    label = lv_label_create(button);
    lv_label_set_text(label, symbol);
    lv_obj_set_style_text_color(label, lv_color_hex(SOUND_METER_TEXT_COLOR), 0);
    lv_obj_center(label);

    label = lv_label_create(parent);
    lv_label_set_text(label, caption);
    lv_obj_set_style_text_color(label, lv_color_hex(SOUND_METER_MUTED_TEXT_COLOR), 0);
    lv_obj_align_to(label, button, LV_ALIGN_OUT_BOTTOM_MID, 0, 6);
    return button;
}

static void UpdateSoundMeterDisplay(SoundMeterPageValues_t *values)
{
    static const char *units[] = {"dBA", "dBC", "dBZ"};
    lv_color_t levelColor;

    levelColor = GetLevelColor(values->currentLevel);
    if (values->readingReady) {
        lv_label_set_text_fmt(values->valueLabel, "%d.%d", values->currentLevel / 10, values->currentLevel % 10);
        lv_label_set_text_fmt(values->minValueLabel, "%d.%d", values->minLevel / 10, values->minLevel % 10);
        lv_label_set_text_fmt(values->maxValueLabel, "%d.%d", values->maxLevel / 10, values->maxLevel % 10);
        lv_label_set_text_fmt(values->leqValueLabel, "%d.%d", values->leqLevel / 10, values->leqLevel % 10);
    } else {
        lv_label_set_text(values->valueLabel, "--.-");
        lv_label_set_text(values->minValueLabel, "--.-");
        lv_label_set_text(values->maxValueLabel, "--.-");
        lv_label_set_text(values->leqValueLabel, "--.-");
    }
    lv_label_set_text(values->unitLabel, units[values->frequencyWeighting]);
    lv_label_set_text_fmt(values->calibrationLabel, "CAL %c%d.%d", values->calibration >= 0 ? '+' : '-', values->calibration >= 0 ? values->calibration / 10 : -values->calibration / 10, values->calibration >= 0 ? values->calibration % 10 : -values->calibration % 10);
    if (values->measurementError) {
        levelColor = lv_color_hex(SOUND_METER_DANGER_COLOR);
        lv_label_set_text(values->stateLabel, "MIC ERROR");
    } else if (!values->running) {
        levelColor = lv_color_hex(SOUND_METER_PURPLE_COLOR);
        lv_label_set_text(values->stateLabel, "PAUSED");
    } else if (!values->readingReady) {
        levelColor = lv_color_hex(SOUND_METER_PURPLE_COLOR);
        lv_label_set_text(values->stateLabel, "STARTING");
    } else {
        lv_label_set_text(values->stateLabel, "LIVE");
    }
    lv_obj_set_style_text_color(values->valueLabel, levelColor, 0);
    lv_obj_set_style_bg_color(values->stateDot, levelColor, 0);
    lv_obj_set_style_shadow_color(values->stateDot, levelColor, 0);
    lv_obj_set_style_shadow_width(values->stateDot, 7, 0);
    lv_obj_set_style_shadow_opa(values->stateDot, LV_OPA_60, 0);
    lv_obj_set_style_text_color(values->stateLabel, levelColor, 0);
    lv_obj_invalidate(values->levelBar);
    lv_obj_invalidate(values->trend);
}

static void UpdateWeightingDisplay(SoundMeterPageValues_t *values)
{
    lv_obj_t *label;
    bool selected;

    for (uint32_t index = 0; index < 3; index++) {
        selected = index == values->frequencyWeighting;
        lv_obj_set_style_bg_opa(values->frequencyButtons[index], selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(values->frequencyButtons[index], lv_color_hex(SOUND_METER_PURPLE_COLOR), 0);
        label = lv_obj_get_child(values->frequencyButtons[index], 0);
        lv_obj_set_style_text_color(label, lv_color_hex(selected ? SOUND_METER_TEXT_COLOR : SOUND_METER_MUTED_TEXT_COLOR), 0);
    }
    for (uint32_t index = 0; index < 2; index++) {
        selected = index == values->timeWeighting;
        lv_obj_set_style_bg_opa(values->timeButtons[index], selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(values->timeButtons[index], lv_color_hex(SOUND_METER_PURPLE_COLOR), 0);
        label = lv_obj_get_child(values->timeButtons[index], 0);
        lv_obj_set_style_text_color(label, lv_color_hex(selected ? SOUND_METER_TEXT_COLOR : SOUND_METER_MUTED_TEXT_COLOR), 0);
    }
}

static void UpdateRunningControl(SoundMeterPageValues_t *values)
{
    if (values->running) {
        lv_label_set_text(values->centerIcon, LV_SYMBOL_PAUSE);
        lv_label_set_text(values->centerCaption, "Pause");
        lv_obj_set_style_bg_color(values->centerInner, lv_color_hex(SOUND_METER_DANGER_COLOR), 0);
        lv_obj_set_style_border_color(values->centerButton, lv_color_hex(SOUND_METER_DANGER_COLOR), 0);
    } else {
        lv_label_set_text(values->centerIcon, LV_SYMBOL_PLAY);
        lv_label_set_text(values->centerCaption, "Start");
        lv_obj_set_style_bg_color(values->centerInner, lv_color_hex(SOUND_METER_PURPLE_COLOR), 0);
        lv_obj_set_style_border_color(values->centerButton, lv_color_hex(SOUND_METER_PURPLE_COLOR), 0);
    }
}

#ifdef SIMULATOR
static void AddSoundMeterSample(SoundMeterPageValues_t *values)
{
    int16_t newLevel;

    newLevel = GenerateSoundMeterSample(values);
    newLevel += values->calibration;
    values->readingReady = true;
    memmove(&values->history[0], &values->history[1], sizeof(values->history) - sizeof(values->history[0]));
    values->history[SOUND_METER_HISTORY_COUNT - 1] = newLevel;
    values->currentLevel = newLevel;
    if (newLevel < values->minLevel) {
        values->minLevel = newLevel;
    }
    if (newLevel > values->maxLevel) {
        values->maxLevel = newLevel;
    }
    values->levelSum += newLevel;
    values->sampleCount++;
    values->leqLevel = (int16_t)(values->levelSum / (int32_t)values->sampleCount);
}

static int16_t GenerateSoundMeterSample(SoundMeterPageValues_t *values)
{
    static const int8_t variations[] = {0, 3, 7, 10, 6, 2, -3, -6, -2, 5, 9, 4, -1, -4, 2, 8};
    int16_t level;
    uint32_t variationIndex;
    uint32_t cyclePosition;

    values->samplePhase++;
    variationIndex = values->samplePhase % (sizeof(variations) / sizeof(variations[0]));
    cyclePosition = values->samplePhase % 240;
    level = 624 + variations[variationIndex];
    if ((cyclePosition >= 120) && (cyclePosition < 150)) {
        level += (int16_t)((cyclePosition - 120) * 15);
    } else if ((cyclePosition >= 150) && (cyclePosition < 180)) {
        level += (int16_t)((180 - cyclePosition) * 15);
    }
    return level;
}
#else
static void UpdateEmbeddedSoundMeter(SoundMeterPageValues_t *values)
{
    SoundMeterReading_t reading;
    bool readingAvailable;

    readingAvailable = SoundMeterGetReading(&reading);
    if (!readingAvailable) {
        return;
    }
    if (reading.state == SOUND_METER_STATE_ERROR) {
        values->measurementError = true;
        values->running = false;
        UpdateRunningControl(values);
        UpdateSoundMeterDisplay(values);
        return;
    }
    if (reading.sequence == values->backendSequence) {
        return;
    }
    values->backendSequence = reading.sequence;
    values->currentLevel = reading.currentLevel;
    values->minLevel = reading.minLevel;
    values->maxLevel = reading.maxLevel;
    values->leqLevel = reading.leqLevel;
    values->readingReady = true;
    memmove(&values->history[0], &values->history[1], sizeof(values->history) - sizeof(values->history[0]));
    values->history[SOUND_METER_HISTORY_COUNT - 1] = reading.currentLevel;
    UpdateSoundMeterDisplay(values);
}
#endif

static void ResetSoundMeterStatistics(SoundMeterPageValues_t *values)
{
    values->minLevel = values->currentLevel;
    values->maxLevel = values->currentLevel;
    values->levelSum = values->currentLevel;
    values->sampleCount = 1;
    values->leqLevel = values->currentLevel;
    for (uint32_t index = 0; index < SOUND_METER_HISTORY_COUNT; index++) {
        values->history[index] = values->currentLevel;
    }
}

static lv_color_t GetLevelColor(int16_t level)
{
    if (level >= SOUND_METER_HIGH_LIMIT) {
        return lv_color_hex(SOUND_METER_DANGER_COLOR);
    }
    if (level >= SOUND_METER_NORMAL_LIMIT) {
        return lv_color_hex(SOUND_METER_ORANGE_COLOR);
    }
    return lv_color_hex(SOUND_METER_CYAN_COLOR);
}

static void SoundMeterBackButtonEventHandler(lv_event_t *event)
{
    lv_event_code_t eventCode;

    eventCode = lv_event_get_code(event);
    if (eventCode == LV_EVENT_CLICKED) {
        EnterPreviousPage();
    }
}

static void FrequencyButtonEventHandler(lv_event_t *event)
{
    SoundMeterPageValues_t *values;
    lv_obj_t *button;
    lv_event_code_t eventCode;

    eventCode = lv_event_get_code(event);
    if (eventCode != LV_EVENT_CLICKED) {
        return;
    }
    values = lv_event_get_user_data(event);
    button = lv_event_get_target(event);
    for (uint32_t index = 0; index < 3; index++) {
        if (button == values->frequencyButtons[index]) {
            values->frequencyWeighting = (uint8_t)index;
#ifndef SIMULATOR
            SoundMeterSetFrequencyWeighting((SoundMeterFrequencyWeighting_t)index);
            values->readingReady = false;
            values->backendSequence = 0;
#endif
            ResetSoundMeterStatistics(values);
            UpdateWeightingDisplay(values);
            UpdateSoundMeterDisplay(values);
            return;
        }
    }
}

static void TimeButtonEventHandler(lv_event_t *event)
{
    SoundMeterPageValues_t *values;
    lv_obj_t *button;
    lv_event_code_t eventCode;

    eventCode = lv_event_get_code(event);
    if (eventCode != LV_EVENT_CLICKED) {
        return;
    }
    values = lv_event_get_user_data(event);
    button = lv_event_get_target(event);
    for (uint32_t index = 0; index < 2; index++) {
        if (button == values->timeButtons[index]) {
            values->timeWeighting = (uint8_t)index;
#ifndef SIMULATOR
            SoundMeterSetTimeWeighting((SoundMeterTimeWeighting_t)index);
            values->readingReady = false;
            values->backendSequence = 0;
#endif
            ResetSoundMeterStatistics(values);
            UpdateWeightingDisplay(values);
            UpdateSoundMeterDisplay(values);
            return;
        }
    }
}

static void CenterButtonEventHandler(lv_event_t *event)
{
    SoundMeterPageValues_t *values;
    lv_event_code_t eventCode;

    eventCode = lv_event_get_code(event);
    if (eventCode != LV_EVENT_CLICKED) {
        return;
    }
    values = lv_event_get_user_data(event);
    if (!values->running) {
#ifndef SIMULATOR
        values->running = SoundMeterStart((SoundMeterFrequencyWeighting_t)values->frequencyWeighting, (SoundMeterTimeWeighting_t)values->timeWeighting, values->calibration);
#else
        values->running = true;
#endif
        values->measurementError = false;
        values->readingReady = false;
        values->backendSequence = 0;
    } else {
#ifndef SIMULATOR
        SoundMeterStop();
#endif
        values->running = false;
    }
    UpdateRunningControl(values);
    UpdateSoundMeterDisplay(values);
}

static void ResetButtonEventHandler(lv_event_t *event)
{
    SoundMeterPageValues_t *values;
    lv_event_code_t eventCode;

    eventCode = lv_event_get_code(event);
    if (eventCode != LV_EVENT_CLICKED) {
        return;
    }
    values = lv_event_get_user_data(event);
#ifndef SIMULATOR
    SoundMeterResetStatistics();
    values->backendSequence = 0;
#endif
    ResetSoundMeterStatistics(values);
    UpdateSoundMeterDisplay(values);
}

static void CalibrationButtonEventHandler(lv_event_t *event)
{
    SoundMeterPageValues_t *values;
    ConfirmWin_t confirmWin = {0};
    lv_event_code_t eventCode;

    eventCode = lv_event_get_code(event);
    if (eventCode != LV_EVENT_CLICKED) {
        return;
    }
    values = lv_event_get_user_data(event);
    if (!values->running || !values->readingReady || values->measurementError) {
        return;
    }
    confirmWin.text = "Use a 94 dB / 1 kHz calibrator.\nCalibrate now?";
    confirmWin.OkHandler = CalibrationConfirmEventHandler;
    CreateConfirmWin(GetPageBackground(), &confirmWin);
}

static void CalibrationConfirmEventHandler(lv_event_t *event)
{
    SoundMeterPageValues_t *values;
    lv_obj_t *confirmBackground;
    lv_event_code_t eventCode;
    int32_t calibration;

    eventCode = lv_event_get_code(event);
    if (eventCode != LV_EVENT_CLICKED) {
        return;
    }
    values = lv_obj_get_user_data(GetPageBackground());
    confirmBackground = lv_event_get_user_data(event);
    if (confirmBackground != NULL) {
        lv_obj_delete(confirmBackground);
    }
    if ((values == NULL) || !values->running || !values->readingReady || values->measurementError) {
        return;
    }
    calibration = values->calibration + 940 - values->currentLevel;
    DeviceSettingsSetSoundMeterCalibration(calibration);
    values->calibration = (int16_t)DeviceSettingsGetSoundMeterCalibration();
    values->calibrationChanged = true;
#ifndef SIMULATOR
    SoundMeterSetCalibration(values->calibration);
    values->backendSequence = 0;
#endif
    ResetSoundMeterStatistics(values);
    UpdateSoundMeterDisplay(values);
}

static void SoundMeterTimerHandler(lv_timer_t *timer)
{
    SoundMeterPageValues_t *values;

    values = lv_timer_get_user_data(timer);
    if (!values->running) {
        return;
    }
#ifdef SIMULATOR
    AddSoundMeterSample(values);
    UpdateSoundMeterDisplay(values);
#else
    UpdateEmbeddedSoundMeter(values);
#endif
}

static void LevelBarDrawHandler(lv_event_t *event)
{
    SoundMeterPageValues_t *values;
    lv_obj_t *object;
    lv_layer_t *layer;
    lv_area_t coordinates;
    lv_draw_line_dsc_t line;
    lv_color_t levelColor;
    int32_t activeBars;
    int32_t objectWidth;
    int32_t x;

    values = lv_event_get_user_data(event);
    object = lv_event_get_target(event);
    layer = lv_event_get_layer(event);
    lv_obj_get_coords(object, &coordinates);
    objectWidth = lv_obj_get_width(object);
    activeBars = (values->currentLevel - 300) * SOUND_METER_LEVEL_BAR_COUNT / 800;
    if (activeBars < 0) {
        activeBars = 0;
    }
    if (activeBars > SOUND_METER_LEVEL_BAR_COUNT) {
        activeBars = SOUND_METER_LEVEL_BAR_COUNT;
    }
    levelColor = GetLevelColor(values->currentLevel);

    lv_draw_line_dsc_init(&line);
    line.width = 5;
    line.round_start = true;
    line.round_end = true;
    for (int32_t index = 0; index < SOUND_METER_LEVEL_BAR_COUNT; index++) {
        x = coordinates.x1 + 3 + index * (objectWidth - 6) / (SOUND_METER_LEVEL_BAR_COUNT - 1);
        line.color = index < activeBars ? levelColor : lv_color_hex(0x3a344a);
        line.opa = index < activeBars ? LV_OPA_COVER : LV_OPA_60;
        line.p1.x = x;
        line.p1.y = coordinates.y1 + 4;
        line.p2.x = x;
        line.p2.y = coordinates.y2 - 4;
        lv_draw_line(layer, &line);
    }
}

static void TrendDrawHandler(lv_event_t *event)
{
    SoundMeterPageValues_t *values;
    lv_obj_t *object;
    lv_layer_t *layer;
    lv_area_t coordinates;
    lv_draw_line_dsc_t line;
    int32_t objectWidth;
    int32_t objectHeight;
    int32_t levelRange;

    values = lv_event_get_user_data(event);
    object = lv_event_get_target(event);
    layer = lv_event_get_layer(event);
    lv_obj_get_coords(object, &coordinates);
    objectWidth = lv_obj_get_width(object);
    objectHeight = lv_obj_get_height(object);

    lv_draw_line_dsc_init(&line);
    line.width = 1;
    line.color = lv_color_hex(0x40384f);
    line.opa = LV_OPA_50;
    for (int32_t index = 1; index < 3; index++) {
        line.p1.x = coordinates.x1;
        line.p1.y = coordinates.y1 + index * objectHeight / 3;
        line.p2.x = coordinates.x2;
        line.p2.y = line.p1.y;
        lv_draw_line(layer, &line);
    }

    line.width = 2;
    line.round_start = true;
    line.round_end = true;
    for (uint32_t index = 1; index < SOUND_METER_HISTORY_COUNT; index++) {
        levelRange = values->history[index] - 350;
        if (levelRange < 0) {
            levelRange = 0;
        }
        if (levelRange > 750) {
            levelRange = 750;
        }
        line.p2.x = coordinates.x1 + (int32_t)index * (objectWidth - 1) / (SOUND_METER_HISTORY_COUNT - 1);
        line.p2.y = coordinates.y2 - levelRange * (objectHeight - 5) / 750 - 2;
        levelRange = values->history[index - 1] - 350;
        if (levelRange < 0) {
            levelRange = 0;
        }
        if (levelRange > 750) {
            levelRange = 750;
        }
        line.p1.x = coordinates.x1 + (int32_t)(index - 1) * (objectWidth - 1) / (SOUND_METER_HISTORY_COUNT - 1);
        line.p1.y = coordinates.y2 - levelRange * (objectHeight - 5) / 750 - 2;
        line.color = GetLevelColor(values->history[index]);
        lv_draw_line(layer, &line);
    }
}
