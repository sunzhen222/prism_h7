#include "page.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "images_declare.h"
#include "navigation_bar.h"
#include "pages_declare.h"
#include "play_music.h"
#include "record_audio.h"
#include "status_bar.h"
#include "user_memory.h"
#include "user_utils.h"
#ifndef SIMULATOR
#include "audio_task.h"
#include "confirm_win.h"
#include "ff.h"
#include "usb_task.h"
#include "user_fs.h"
#endif

#define RECORDER_TIMER_PERIOD_MS      100
#define RECORDER_SPACE_REFRESH_TICKS  50
#define RECORDER_WAVEFORM_BAR_COUNT   42
#define RECORDER_WAVEFORM_HEIGHT      68
#define RECORDER_PATH_LENGTH          64
#define RECORDER_WAV_HEADER_SIZE      44
#define RECORDER_MIN_FREE_SPACE_BYTES (2 * 1024 * 1024)
#define RECORDER_ACCENT_COLOR         0xff4f70
#define RECORDER_PURPLE_COLOR         0x7b61ff
#define RECORDER_CYAN_COLOR           0x42d9c8
#define RECORDER_TEXT_COLOR           0xf7f4ff
#define RECORDER_MUTED_TEXT_COLOR     0x8f89aa
#define RECORDER_SURFACE_COLOR        0x181525
#define RECORDER_SURFACE_LIGHT_COLOR  0x24203a

typedef enum {
    RECORDER_STATE_READY = 0,
    RECORDER_STATE_RECORDING,
    RECORDER_STATE_PAUSED,
    RECORDER_STATE_REVIEW,
    RECORDER_STATE_PLAYING,
} RecorderState_t;

typedef struct {
    lv_obj_t *statusPill;
    lv_obj_t *statusDot;
    lv_obj_t *statusLabel;
    lv_obj_t *timeLabel;
    lv_obj_t *waveform;
    lv_obj_t *hintLabel;
    lv_obj_t *spaceLabel;
    lv_obj_t *leftButton;
    lv_obj_t *leftIcon;
    lv_obj_t *leftCaption;
    lv_obj_t *centerButton;
    lv_obj_t *centerInner;
    lv_obj_t *centerIcon;
    lv_obj_t *rightButton;
    lv_obj_t *rightIcon;
    lv_obj_t *rightCaption;
    lv_obj_t *playbackButton;
    lv_timer_t *uiTimer;
    RecorderState_t state;
    uint32_t elapsedDeciseconds;
    uint32_t playbackDeciseconds;
    uint32_t freeSpaceBytes;
    uint16_t waveformPhase;
    uint16_t spaceRefreshTicks;
    bool localStorageActive;
    bool recordFilePending;
    char recordPath[RECORDER_PATH_LENGTH];
} RecorderPageValues_t;

static void RecorderPageInit(void);
static void RecorderPageDeinit(void);
static void RecorderPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void CreateRecorderNavigationBar(void);
static void CreateRecorderContent(RecorderPageValues_t *values);
static lv_obj_t *CreateSideButton(lv_obj_t *parent, int32_t x, lv_obj_t **icon, lv_obj_t **caption);
static void CreateCenterButton(RecorderPageValues_t *values, lv_obj_t *parent);
static void UpdateRecorderDisplay(RecorderPageValues_t *values);
static void UpdateRecorderTime(RecorderPageValues_t *values);
static void UpdateRecorderSpace(RecorderPageValues_t *values);
static void ResetRecorder(RecorderPageValues_t *values);
static void SetControlVisible(lv_obj_t *button, lv_obj_t *caption, bool visible);
static void RecorderBackButtonEventHandler(lv_event_t *event);
static void PlaybackButtonEventHandler(lv_event_t *event);
static void CenterButtonEventHandler(lv_event_t *event);
static void LeftButtonEventHandler(lv_event_t *event);
static void RightButtonEventHandler(lv_event_t *event);
static void RecorderTimerHandler(lv_timer_t *timer);
static void WaveformDrawHandler(lv_event_t *event);
#ifndef SIMULATOR
static bool PrepareRecordingPath(RecorderPageValues_t *values);
static bool StartRecording(RecorderPageValues_t *values);
static void StopRecording(RecorderPageValues_t *values, bool keepFile, bool waitForStop);
static void ShowRecorderWarning(const char *text);
#endif

Page_t g_recorderPage = {
    .init = RecorderPageInit,
    .deinit = RecorderPageDeinit,
    .msgHandler = RecorderPageMsgHandler,
    .fullScreen = false,
};

static void RecorderPageInit(void)
{
    RecorderPageValues_t *values;
    lv_obj_t *background;
    bool storageReady = true;

    PlayMusicPause();
    values = SRAM_MALLOC(sizeof(RecorderPageValues_t));
    memset(values, 0, sizeof(RecorderPageValues_t));
    values->state = RECORDER_STATE_READY;
#ifndef SIMULATOR
    storageReady = UsbMscSuspendForLocalStorage();
#endif
    values->localStorageActive = storageReady;
    background = GetPageBackground();
    lv_obj_set_user_data(background, values);
    lv_obj_set_style_bg_color(background, lv_color_black(), 0);
    lv_obj_set_style_border_width(background, 0, 0);
    lv_obj_set_style_pad_all(background, 0, 0);

    CreateRecorderNavigationBar();
    CreateRecorderContent(values);
    UpdateRecorderSpace(values);
    UpdateRecorderDisplay(values);
    values->uiTimer = lv_timer_create(RecorderTimerHandler, RECORDER_TIMER_PERIOD_MS, values);
}

static void RecorderPageDeinit(void)
{
    RecorderPageValues_t *values;
#ifndef SIMULATOR
    bool resumeReady;
#endif

    values = lv_obj_get_user_data(GetPageBackground());
#ifndef SIMULATOR
    if (values->recordFilePending) {
        StopRecording(values, false, true);
    }
    if (values->localStorageActive) {
        resumeReady = UsbMscResumeFromLocalStorage();
        if (!resumeReady) {
            printf("recorder usb storage resume failed\n");
        }
    }
#endif
    if (values->uiTimer != NULL) {
        lv_timer_delete(values->uiTimer);
    }
    SRAM_FREE(values);
}

static void RecorderPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(code);
    UNUSED(data);
    UNUSED(dataLen);
}

static void CreateRecorderNavigationBar(void)
{
    NavigationBar_t navigationBar = {
        .leftImgSrc = &img_back,
        .leftBtnCb = RecorderBackButtonEventHandler,
        .rightImgSrc = NULL,
        .rightBtnCb = NULL,
        .middleText = "Recorder",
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

static void CreateRecorderContent(RecorderPageValues_t *values)
{
    lv_obj_t *content;
    lv_obj_t *waveformCard;
    lv_obj_t *formatLabel;

    content = lv_obj_create(GetPageBackground());
    lv_obj_remove_style_all(content);
    lv_obj_set_size(content, lv_pct(100), lv_display_get_vertical_resolution(NULL) - STATUS_BAR_HEIGHT - NAVIGATION_BAR_HEIGHT);
    lv_obj_align(content, LV_ALIGN_TOP_LEFT, 0, NAVIGATION_BAR_HEIGHT);
    lv_obj_set_style_bg_color(content, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_COVER, 0);
    lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE);

    values->statusPill = lv_obj_create(content);
    lv_obj_set_size(values->statusPill, 126, 26);
    lv_obj_align(values->statusPill, LV_ALIGN_TOP_MID, 0, 18);
    lv_obj_set_style_radius(values->statusPill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(values->statusPill, lv_color_hex(RECORDER_SURFACE_LIGHT_COLOR), 0);
    lv_obj_set_style_border_width(values->statusPill, 0, 0);
    lv_obj_set_style_pad_all(values->statusPill, 0, 0);
    lv_obj_remove_flag(values->statusPill, LV_OBJ_FLAG_SCROLLABLE);

    values->statusDot = lv_obj_create(values->statusPill);
    lv_obj_set_size(values->statusDot, 8, 8);
    lv_obj_align(values->statusDot, LV_ALIGN_LEFT_MID, 13, 0);
    lv_obj_set_style_radius(values->statusDot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(values->statusDot, 0, 0);
    lv_obj_remove_flag(values->statusDot, LV_OBJ_FLAG_SCROLLABLE);

    values->statusLabel = lv_label_create(values->statusPill);
    lv_obj_set_width(values->statusLabel, 94);
    lv_obj_set_style_text_align(values->statusLabel, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(values->statusLabel, lv_color_hex(RECORDER_TEXT_COLOR), 0);
    lv_obj_align(values->statusLabel, LV_ALIGN_RIGHT_MID, -5, 0);

    values->timeLabel = lv_label_create(content);
    lv_label_set_text(values->timeLabel, "00:00.0");
    lv_obj_set_style_text_font(values->timeLabel, &lv_font_montserrat_32, 0);
    lv_obj_set_style_text_color(values->timeLabel, lv_color_hex(RECORDER_TEXT_COLOR), 0);
    lv_obj_set_style_text_letter_space(values->timeLabel, 2, 0);
    lv_obj_align(values->timeLabel, LV_ALIGN_TOP_MID, 0, 53);

    waveformCard = lv_obj_create(content);
    lv_obj_set_size(waveformCard, 280, 112);
    lv_obj_align(waveformCard, LV_ALIGN_TOP_MID, 0, 101);
    lv_obj_set_style_radius(waveformCard, 18, 0);
    lv_obj_set_style_bg_color(waveformCard, lv_color_hex(RECORDER_SURFACE_COLOR), 0);
    lv_obj_set_style_bg_grad_color(waveformCard, lv_color_hex(0x211a38), 0);
    lv_obj_set_style_bg_grad_dir(waveformCard, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_border_color(waveformCard, lv_color_hex(0x332b50), 0);
    lv_obj_set_style_border_width(waveformCard, 1, 0);
    lv_obj_set_style_pad_all(waveformCard, 0, 0);
    lv_obj_remove_flag(waveformCard, LV_OBJ_FLAG_SCROLLABLE);

    formatLabel = lv_label_create(waveformCard);
    lv_label_set_text(formatLabel, "WAV   " LV_SYMBOL_BULLET "   48 KHZ   " LV_SYMBOL_BULLET "   MONO");
    lv_obj_set_style_text_color(formatLabel, lv_color_hex(RECORDER_MUTED_TEXT_COLOR), 0);
    lv_obj_align(formatLabel, LV_ALIGN_TOP_MID, 0, 8);

    values->waveform = lv_obj_create(waveformCard);
    lv_obj_remove_style_all(values->waveform);
    lv_obj_set_size(values->waveform, 252, RECORDER_WAVEFORM_HEIGHT);
    lv_obj_align(values->waveform, LV_ALIGN_BOTTOM_MID, 0, -7);
    lv_obj_remove_flag(values->waveform, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(values->waveform, WaveformDrawHandler, LV_EVENT_DRAW_MAIN, values);

    values->hintLabel = lv_label_create(content);
    lv_obj_set_width(values->hintLabel, 280);
    lv_obj_set_style_text_align(values->hintLabel, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(values->hintLabel, lv_color_hex(RECORDER_MUTED_TEXT_COLOR), 0);
    lv_obj_align(values->hintLabel, LV_ALIGN_TOP_MID, 0, 225);

    values->spaceLabel = lv_label_create(content);
    lv_obj_set_width(values->spaceLabel, 280);
    lv_obj_set_style_text_align(values->spaceLabel, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(values->spaceLabel, lv_color_hex(RECORDER_CYAN_COLOR), 0);
    lv_obj_align(values->spaceLabel, LV_ALIGN_TOP_MID, 0, 248);

    values->leftButton = CreateSideButton(content, -92, &values->leftIcon, &values->leftCaption);
    lv_obj_add_event_cb(values->leftButton, LeftButtonEventHandler, LV_EVENT_CLICKED, values);
    CreateCenterButton(values, content);
    values->rightButton = CreateSideButton(content, 92, &values->rightIcon, &values->rightCaption);
    lv_obj_add_event_cb(values->rightButton, RightButtonEventHandler, LV_EVENT_CLICKED, values);

    values->playbackButton = lv_button_create(content);
    lv_obj_set_size(values->playbackButton, 190, 34);
    lv_obj_align(values->playbackButton, LV_ALIGN_TOP_MID, 0, 370);
    lv_obj_set_style_radius(values->playbackButton, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(values->playbackButton, lv_color_hex(0x211a38), 0);
    lv_obj_set_style_bg_color(values->playbackButton, lv_color_hex(0x352a59), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(values->playbackButton, lv_color_hex(0x3b315c), 0);
    lv_obj_set_style_border_width(values->playbackButton, 1, 0);
    lv_obj_set_style_shadow_width(values->playbackButton, 0, 0);
    lv_obj_add_event_cb(values->playbackButton, PlaybackButtonEventHandler, LV_EVENT_CLICKED, NULL);
    formatLabel = lv_label_create(values->playbackButton);
    lv_label_set_text(formatLabel, LV_SYMBOL_LIST "  Recordings  " LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_color(formatLabel, lv_color_hex(RECORDER_TEXT_COLOR), 0);
    lv_obj_center(formatLabel);
}

static lv_obj_t *CreateSideButton(lv_obj_t *parent, int32_t x, lv_obj_t **icon, lv_obj_t **caption)
{
    lv_obj_t *button;

    button = lv_button_create(parent);
    lv_obj_set_size(button, 52, 52);
    lv_obj_align(button, LV_ALIGN_TOP_MID, x, 292);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(RECORDER_SURFACE_LIGHT_COLOR), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x393252), LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(button, 0, 0);

    *icon = lv_label_create(button);
    lv_obj_set_style_text_color(*icon, lv_color_hex(RECORDER_TEXT_COLOR), 0);
    lv_obj_center(*icon);

    *caption = lv_label_create(parent);
    lv_obj_set_style_text_color(*caption, lv_color_hex(RECORDER_MUTED_TEXT_COLOR), 0);
    lv_obj_align_to(*caption, button, LV_ALIGN_OUT_BOTTOM_MID, 0, 7);
    return button;
}

static void CreateCenterButton(RecorderPageValues_t *values, lv_obj_t *parent)
{
    values->centerButton = lv_button_create(parent);
    lv_obj_set_size(values->centerButton, 82, 82);
    lv_obj_align(values->centerButton, LV_ALIGN_TOP_MID, 0, 277);
    lv_obj_set_style_radius(values->centerButton, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(values->centerButton, lv_color_hex(0x171321), 0);
    lv_obj_set_style_border_color(values->centerButton, lv_color_hex(RECORDER_ACCENT_COLOR), 0);
    lv_obj_set_style_border_width(values->centerButton, 2, 0);
    lv_obj_set_style_shadow_width(values->centerButton, 18, 0);
    lv_obj_set_style_shadow_color(values->centerButton, lv_color_hex(RECORDER_ACCENT_COLOR), 0);
    lv_obj_set_style_shadow_opa(values->centerButton, LV_OPA_20, 0);
    lv_obj_add_event_cb(values->centerButton, CenterButtonEventHandler, LV_EVENT_CLICKED, values);

    values->centerInner = lv_obj_create(values->centerButton);
    lv_obj_set_size(values->centerInner, 62, 62);
    lv_obj_set_style_radius(values->centerInner, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(values->centerInner, lv_color_hex(RECORDER_ACCENT_COLOR), 0);
    lv_obj_set_style_border_width(values->centerInner, 0, 0);
    lv_obj_set_style_pad_all(values->centerInner, 0, 0);
    lv_obj_center(values->centerInner);
    lv_obj_remove_flag(values->centerInner, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    values->centerIcon = lv_label_create(values->centerInner);
    lv_obj_set_style_text_color(values->centerIcon, lv_color_white(), 0);
    lv_obj_center(values->centerIcon);
    lv_obj_remove_flag(values->centerIcon, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
}

static void UpdateRecorderDisplay(RecorderPageValues_t *values)
{
    lv_color_t stateColor;
    const char *stateText;
    const char *hintText;

    stateColor = lv_color_hex(RECORDER_CYAN_COLOR);
    stateText = "READY";
    hintText = "tap to start a new recording";
    SetControlVisible(values->leftButton, values->leftCaption, false);
    SetControlVisible(values->rightButton, values->rightCaption, false);
    lv_label_set_text(values->centerIcon, "");
    lv_obj_set_style_bg_color(values->centerInner, lv_color_hex(RECORDER_ACCENT_COLOR), 0);
    lv_obj_set_style_border_color(values->centerButton, lv_color_hex(RECORDER_ACCENT_COLOR), 0);
    lv_obj_remove_flag(values->playbackButton, LV_OBJ_FLAG_HIDDEN);

    if (values->state == RECORDER_STATE_RECORDING) {
        stateColor = lv_color_hex(RECORDER_ACCENT_COLOR);
        stateText = "RECORDING";
        hintText = "capturing audio";
        SetControlVisible(values->leftButton, values->leftCaption, true);
        SetControlVisible(values->rightButton, values->rightCaption, true);
        lv_label_set_text(values->leftIcon, LV_SYMBOL_CLOSE);
        lv_label_set_text(values->leftCaption, "Cancel");
        lv_label_set_text(values->centerIcon, LV_SYMBOL_PAUSE);
        lv_label_set_text(values->rightIcon, LV_SYMBOL_STOP);
        lv_label_set_text(values->rightCaption, "Finish");
    } else if (values->state == RECORDER_STATE_PAUSED) {
        stateColor = lv_color_hex(0xffb84d);
        stateText = "PAUSED";
        hintText = "recording paused";
        SetControlVisible(values->leftButton, values->leftCaption, true);
        SetControlVisible(values->rightButton, values->rightCaption, true);
        lv_label_set_text(values->leftIcon, LV_SYMBOL_CLOSE);
        lv_label_set_text(values->leftCaption, "Cancel");
        lv_label_set_text(values->centerIcon, LV_SYMBOL_PLAY);
        lv_label_set_text(values->rightIcon, LV_SYMBOL_STOP);
        lv_label_set_text(values->rightCaption, "Finish");
    } else if (values->state == RECORDER_STATE_REVIEW) {
        stateColor = lv_color_hex(RECORDER_CYAN_COLOR);
        stateText = "REVIEW";
        hintText = "listen before saving";
        SetControlVisible(values->leftButton, values->leftCaption, true);
        SetControlVisible(values->rightButton, values->rightCaption, true);
        lv_label_set_text(values->leftIcon, LV_SYMBOL_TRASH);
        lv_label_set_text(values->leftCaption, "Delete");
        lv_label_set_text(values->centerIcon, LV_SYMBOL_PLAY);
        lv_label_set_text(values->rightIcon, LV_SYMBOL_SAVE);
        lv_label_set_text(values->rightCaption, "Save");
        lv_obj_set_style_bg_color(values->centerInner, lv_color_hex(RECORDER_PURPLE_COLOR), 0);
        lv_obj_set_style_border_color(values->centerButton, lv_color_hex(RECORDER_PURPLE_COLOR), 0);
    } else if (values->state == RECORDER_STATE_PLAYING) {
        stateColor = lv_color_hex(RECORDER_PURPLE_COLOR);
        stateText = "PLAYING";
        hintText = "previewing recording";
        SetControlVisible(values->leftButton, values->leftCaption, true);
        SetControlVisible(values->rightButton, values->rightCaption, true);
        lv_label_set_text(values->leftIcon, LV_SYMBOL_TRASH);
        lv_label_set_text(values->leftCaption, "Delete");
        lv_label_set_text(values->centerIcon, LV_SYMBOL_PAUSE);
        lv_label_set_text(values->rightIcon, LV_SYMBOL_SAVE);
        lv_label_set_text(values->rightCaption, "Save");
        lv_obj_set_style_bg_color(values->centerInner, lv_color_hex(RECORDER_PURPLE_COLOR), 0);
        lv_obj_set_style_border_color(values->centerButton, lv_color_hex(RECORDER_PURPLE_COLOR), 0);
    }

    if (values->state != RECORDER_STATE_READY) {
        lv_obj_add_flag(values->playbackButton, LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_set_style_bg_color(values->statusDot, stateColor, 0);
    lv_obj_set_style_shadow_color(values->statusDot, stateColor, 0);
    lv_obj_set_style_shadow_width(values->statusDot, 7, 0);
    lv_obj_set_style_shadow_opa(values->statusDot, LV_OPA_60, 0);
    lv_label_set_text(values->statusLabel, stateText);
    lv_label_set_text(values->hintLabel, hintText);
    UpdateRecorderTime(values);
    lv_obj_invalidate(values->waveform);
}

static void UpdateRecorderTime(RecorderPageValues_t *values)
{
    uint32_t displayTime;
    uint32_t minutes;
    uint32_t seconds;
    uint32_t tenths;

    displayTime = values->elapsedDeciseconds;
    if (values->state == RECORDER_STATE_PLAYING) {
        displayTime = values->playbackDeciseconds;
    }
    minutes = displayTime / 600;
    seconds = (displayTime / 10) % 60;
    tenths = displayTime % 10;
    lv_label_set_text_fmt(values->timeLabel, "%02lu:%02lu.%lu", (unsigned long)minutes, (unsigned long)seconds, (unsigned long)tenths);
}

static void UpdateRecorderSpace(RecorderPageValues_t *values)
{
#ifndef SIMULATOR
    uint32_t availableTenths;
    bool spaceReady;

    if (!values->localStorageActive) {
        lv_label_set_text(values->spaceLabel, "storage unavailable");
        return;
    }
    spaceReady = FsGetFreeSpace("0:", &values->freeSpaceBytes);
    if (!spaceReady) {
        lv_label_set_text(values->spaceLabel, "storage unavailable");
        return;
    }
    availableTenths = (uint32_t)(((uint64_t)values->freeSpaceBytes * 10) / (1024 * 1024));
    lv_label_set_text_fmt(values->spaceLabel, "%lu.%lu MB available", (unsigned long)(availableTenths / 10), (unsigned long)(availableTenths % 10));
#else
    lv_label_set_text(values->spaceLabel, "storage simulation");
#endif
}

static void ResetRecorder(RecorderPageValues_t *values)
{
    values->state = RECORDER_STATE_READY;
    values->elapsedDeciseconds = 0;
    values->playbackDeciseconds = 0;
    values->waveformPhase = 0;
    UpdateRecorderDisplay(values);
}

static void SetControlVisible(lv_obj_t *button, lv_obj_t *caption, bool visible)
{
    if (visible) {
        lv_obj_remove_flag(button, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(caption, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(button, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(caption, LV_OBJ_FLAG_HIDDEN);
    }
}

static void CenterButtonEventHandler(lv_event_t *event)
{
    RecorderPageValues_t *values;
#ifndef SIMULATOR
    bool playbackQueued;
    bool started;
#endif

    values = lv_event_get_user_data(event);
    if (values->state == RECORDER_STATE_READY) {
#ifndef SIMULATOR
        started = StartRecording(values);
        if (!started) {
            return;
        }
#endif
        values->elapsedDeciseconds = 0;
        values->playbackDeciseconds = 0;
        values->state = RECORDER_STATE_RECORDING;
    } else if (values->state == RECORDER_STATE_RECORDING) {
#ifndef SIMULATOR
        AudioTaskPause();
#endif
        values->state = RECORDER_STATE_PAUSED;
    } else if (values->state == RECORDER_STATE_PAUSED) {
#ifndef SIMULATOR
        AudioTaskResume();
#endif
        values->state = RECORDER_STATE_RECORDING;
    } else if (values->state == RECORDER_STATE_REVIEW) {
#ifndef SIMULATOR
        playbackQueued = AudioTaskPlayWavMaxVolume(values->recordPath, 0);
        if (!playbackQueued) {
            ShowRecorderWarning("Unable to play recording");
            return;
        }
#endif
        values->playbackDeciseconds = 0;
        values->state = RECORDER_STATE_PLAYING;
    } else if (values->state == RECORDER_STATE_PLAYING) {
#ifndef SIMULATOR
        AudioTaskPause();
#endif
        values->state = RECORDER_STATE_REVIEW;
    }
    UpdateRecorderDisplay(values);
}

static void PlaybackButtonEventHandler(lv_event_t *event)
{
    lv_event_code_t eventCode;

    eventCode = lv_event_get_code(event);
    if (eventCode == LV_EVENT_CLICKED) {
        EnterNewPage(&g_recordPlaybackPage);
    }
}

static void RecorderBackButtonEventHandler(lv_event_t *event)
{
    lv_event_code_t eventCode;

    eventCode = lv_event_get_code(event);
    if (eventCode == LV_EVENT_CLICKED) {
        EnterPreviousPage();
    }
}

static void LeftButtonEventHandler(lv_event_t *event)
{
    RecorderPageValues_t *values;

    values = lv_event_get_user_data(event);
#ifndef SIMULATOR
    if (values->recordFilePending) {
        StopRecording(values, false, true);
    }
#endif
    ResetRecorder(values);
}

static void RightButtonEventHandler(lv_event_t *event)
{
    RecorderPageValues_t *values;

    values = lv_event_get_user_data(event);
    if ((values->state == RECORDER_STATE_RECORDING) || (values->state == RECORDER_STATE_PAUSED)) {
        if (values->elapsedDeciseconds == 0) {
            return;
        }
#ifndef SIMULATOR
        StopRecording(values, true, false);
#endif
        values->state = RECORDER_STATE_REVIEW;
        values->playbackDeciseconds = 0;
        UpdateRecorderDisplay(values);
        return;
    }
    if ((values->state == RECORDER_STATE_REVIEW) || (values->state == RECORDER_STATE_PLAYING)) {
        const char *savedName;

#ifndef SIMULATOR
        AudioTaskStopAndWait(UINT32_MAX);
        values->recordFilePending = false;
        savedName = strrchr(values->recordPath, '/');
        if (savedName == NULL) {
            savedName = values->recordPath;
        } else {
            savedName++;
        }
#else
        savedName = "rec_0001.wav";
#endif
        ResetRecorder(values);
        lv_label_set_text_fmt(values->hintLabel, "saved as %s", savedName);
    }
}

static void RecorderTimerHandler(lv_timer_t *timer)
{
    RecorderPageValues_t *values;
    bool stateChanged;
#ifndef SIMULATOR
    AudioTaskRecordState_t recordState;
#endif

    values = lv_timer_get_user_data(timer);
    stateChanged = false;
#ifndef SIMULATOR
    recordState = AudioTaskGetRecordState();
    if (((values->state == RECORDER_STATE_RECORDING) || (values->state == RECORDER_STATE_PAUSED)) &&
            (recordState == AUDIO_TASK_RECORD_SPACE_LIMIT)) {
        values->state = RECORDER_STATE_REVIEW;
        values->playbackDeciseconds = 0;
        stateChanged = true;
    } else if (((values->state == RECORDER_STATE_RECORDING) || (values->state == RECORDER_STATE_PAUSED)) &&
               (recordState == AUDIO_TASK_RECORD_ERROR)) {
        StopRecording(values, false, true);
        ResetRecorder(values);
        ShowRecorderWarning("Recording failed");
        return;
    }
#endif
    if (values->state == RECORDER_STATE_RECORDING) {
        values->elapsedDeciseconds++;
        values->waveformPhase = (values->waveformPhase + 11) % 360;
    } else if (values->state == RECORDER_STATE_PLAYING) {
        values->playbackDeciseconds++;
        values->waveformPhase = (values->waveformPhase + 7) % 360;
        if (values->playbackDeciseconds >= values->elapsedDeciseconds) {
            values->playbackDeciseconds = 0;
            values->state = RECORDER_STATE_REVIEW;
            stateChanged = true;
        }
    }

    if (stateChanged) {
        UpdateRecorderDisplay(values);
#ifndef SIMULATOR
        if (recordState == AUDIO_TASK_RECORD_SPACE_LIMIT) {
            lv_label_set_text(values->hintLabel, "stopped to keep 2 MB free");
        }
#endif
    } else {
        UpdateRecorderTime(values);
        lv_obj_invalidate(values->waveform);
    }
    if (values->state == RECORDER_STATE_RECORDING) {
        uint8_t pulseOpacity;
        int32_t pulseWave;

        pulseWave = lv_trigo_sin((int16_t)(values->waveformPhase * 2));
        pulseOpacity = (uint8_t)(100 + ((pulseWave + LV_TRIGO_SIN_MAX) * 100 / (LV_TRIGO_SIN_MAX * 2)));
        lv_obj_set_style_border_opa(values->centerButton, pulseOpacity, 0);
    } else {
        lv_obj_set_style_border_opa(values->centerButton, LV_OPA_COVER, 0);
    }

    values->spaceRefreshTicks++;
    if (values->spaceRefreshTicks >= RECORDER_SPACE_REFRESH_TICKS) {
        values->spaceRefreshTicks = 0;
        UpdateRecorderSpace(values);
    }
}

#ifndef SIMULATOR
static bool PrepareRecordingPath(RecorderPageValues_t *values)
{
    FILINFO fileInfo;
    FRESULT result;
    uint32_t takeNumber;
    bool accessReady;
    bool pathReady;

    accessReady = FsMcuAccessBegin();
    if (!accessReady) {
        return false;
    }
    result = f_stat(RECORD_AUDIO_DIRECTORY_PATH, &fileInfo);
    if (result == FR_NO_FILE) {
        result = f_mkdir(RECORD_AUDIO_DIRECTORY_PATH);
    } else if ((result == FR_OK) && ((fileInfo.fattrib & AM_DIR) == 0)) {
        result = FR_INVALID_NAME;
    }
    if (result != FR_OK) {
        FsMcuAccessEnd();
        return false;
    }

    pathReady = false;
    for (takeNumber = 1; takeNumber <= 9999; takeNumber++) {
        snprintf(values->recordPath, sizeof(values->recordPath), RECORD_AUDIO_DIRECTORY_PATH "/rec_%04lu.wav", (unsigned long)takeNumber);
        result = f_stat(values->recordPath, &fileInfo);
        if (result == FR_NO_FILE) {
            pathReady = true;
            break;
        }
        if (result != FR_OK) {
            break;
        }
    }
    FsMcuAccessEnd();
    return pathReady;
}

static bool StartRecording(RecorderPageValues_t *values)
{
    uint32_t maxDataSize;
    bool pathReady;
    bool spaceReady;
    bool recordQueued;

    if (!values->localStorageActive) {
        ShowRecorderWarning("Storage is unavailable");
        return false;
    }
    pathReady = PrepareRecordingPath(values);
    if (!pathReady) {
        ShowRecorderWarning("Unable to create recording file");
        return false;
    }
    spaceReady = FsGetFreeSpace("0:", &values->freeSpaceBytes);
    if (!spaceReady) {
        ShowRecorderWarning("Unable to check storage space");
        return false;
    }
    if (values->freeSpaceBytes < RECORDER_MIN_FREE_SPACE_BYTES + RECORDER_WAV_HEADER_SIZE + sizeof(int16_t)) {
        ShowRecorderWarning("Storage space is insufficient");
        return false;
    }

    maxDataSize = values->freeSpaceBytes - RECORDER_MIN_FREE_SPACE_BYTES - RECORDER_WAV_HEADER_SIZE;
    maxDataSize &= ~(uint32_t)(sizeof(int16_t) - 1);
    recordQueued = AudioTaskRecord(values->recordPath, maxDataSize);
    if (!recordQueued) {
        ShowRecorderWarning("Unable to start recording");
        return false;
    }
    values->recordFilePending = true;
    values->spaceRefreshTicks = 0;
    return true;
}

static void StopRecording(RecorderPageValues_t *values, bool keepFile, bool waitForStop)
{
    FRESULT result;
    bool accessReady;

    AudioTaskRecordStop(keepFile);
    if (waitForStop) {
        AudioTaskStopAndWait(UINT32_MAX);
    }
    if (!keepFile) {
        accessReady = FsMcuAccessBegin();
        if (accessReady) {
            result = f_unlink(values->recordPath);
            FsMcuAccessEnd();
            if ((result != FR_OK) && (result != FR_NO_FILE)) {
                printf("recorder file delete failed, error=%u\n", (unsigned int)result);
            }
        }
        values->recordFilePending = false;
        values->recordPath[0] = '\0';
    }
}

static void ShowRecorderWarning(const char *text)
{
    ConfirmWin_t confirmWin = {0};
    lv_obj_t *pageBackground;

    confirmWin.text = text;
    confirmWin.singleOk = true;
    pageBackground = GetPageBackground();
    lv_obj_update_layout(pageBackground);
    CreateConfirmWin(pageBackground, &confirmWin);
}
#endif

static void WaveformDrawHandler(lv_event_t *event)
{
    RecorderPageValues_t *values;
    lv_obj_t *object;
    lv_layer_t *layer;
    lv_area_t coordinates;
    lv_draw_line_dsc_t line;
    int32_t centerY;
    int32_t objectWidth;
    int32_t amplitudeLimit;

    values = lv_event_get_user_data(event);
    object = lv_event_get_target(event);
    layer = lv_event_get_layer(event);
    lv_obj_get_coords(object, &coordinates);
    objectWidth = lv_obj_get_width(object);
    centerY = coordinates.y1 + RECORDER_WAVEFORM_HEIGHT / 2;

    lv_draw_line_dsc_init(&line);
    line.width = 1;
    line.color = lv_color_hex(0x39334e);
    line.opa = LV_OPA_50;
    line.p1.x = coordinates.x1;
    line.p1.y = centerY;
    line.p2.x = coordinates.x2;
    line.p2.y = centerY;
    lv_draw_line(layer, &line);

    amplitudeLimit = 5;
    if (values->state == RECORDER_STATE_RECORDING) {
        amplitudeLimit = 28;
    } else if (values->state == RECORDER_STATE_PAUSED) {
        amplitudeLimit = 17;
    } else if ((values->state == RECORDER_STATE_REVIEW) || (values->state == RECORDER_STATE_PLAYING)) {
        amplitudeLimit = 24;
    }

    line.width = 3;
    line.round_start = true;
    line.round_end = true;
    line.opa = LV_OPA_COVER;
    for (uint32_t index = 0; index < RECORDER_WAVEFORM_BAR_COUNT; index++) {
        int32_t angle;
        int32_t wave;
        int32_t height;
        int32_t x;
        uint8_t mixRatio;

        angle = (int32_t)index * 37 + values->waveformPhase * 3;
        wave = lv_trigo_sin((int16_t)angle);
        if (wave < 0) {
            wave = -wave;
        }
        height = 3 + wave * amplitudeLimit / LV_TRIGO_SIN_MAX;
        x = coordinates.x1 + 2 + (int32_t)index * (objectWidth - 4) / (RECORDER_WAVEFORM_BAR_COUNT - 1);
        mixRatio = (uint8_t)(index * 255 / (RECORDER_WAVEFORM_BAR_COUNT - 1));
        line.color = lv_color_mix(lv_color_hex(RECORDER_ACCENT_COLOR), lv_color_hex(RECORDER_CYAN_COLOR), mixRatio);
        if (values->state == RECORDER_STATE_READY) {
            line.color = lv_color_hex(0x5e5877);
        } else if (values->state == RECORDER_STATE_PAUSED) {
            line.color = lv_color_hex(0x8b819e);
        } else if ((values->state == RECORDER_STATE_PLAYING) && (values->elapsedDeciseconds > 0)) {
            uint32_t playbackIndex;

            playbackIndex = values->playbackDeciseconds * RECORDER_WAVEFORM_BAR_COUNT / values->elapsedDeciseconds;
            if (index > playbackIndex) {
                line.color = lv_color_hex(0x49435e);
            }
        }
        line.p1.x = x;
        line.p1.y = centerY - height;
        line.p2.x = x;
        line.p2.y = centerY + height;
        lv_draw_line(layer, &line);
    }
}
