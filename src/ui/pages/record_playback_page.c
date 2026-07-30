#include "page.h"

#include <stdint.h>
#include <string.h>

#include "images_declare.h"
#include "navigation_bar.h"
#include "status_bar.h"
#include "user_memory.h"
#include "user_utils.h"

#define PLAYBACK_FILE_COUNT            10
#define PLAYBACK_TIMER_PERIOD_MS       100
#define PLAYBACK_WAVEFORM_BAR_COUNT    42
#define PLAYBACK_ACCENT_COLOR          0x7b61ff
#define PLAYBACK_CYAN_COLOR            0x42d9c8
#define PLAYBACK_TEXT_COLOR            0xf7f4ff
#define PLAYBACK_MUTED_TEXT_COLOR      0x8f89aa
#define PLAYBACK_SURFACE_COLOR         0x181525
#define PLAYBACK_SURFACE_LIGHT_COLOR   0x24203a

typedef enum {
    PLAYBACK_STATE_STOPPED = 0,
    PLAYBACK_STATE_PLAYING,
    PLAYBACK_STATE_PAUSED,
} PlaybackState_t;

typedef struct {
    const char *name;
    const char *date;
    uint32_t durationDeciseconds;
} PlaybackFile_t;

typedef struct {
    lv_obj_t *content;
    lv_obj_t *titleLabel;
    lv_obj_t *metaLabel;
    lv_obj_t *waveform;
    lv_obj_t *progressSlider;
    lv_obj_t *timeLabel;
    lv_obj_t *playButton;
    lv_obj_t *playIcon;
    lv_obj_t *fileButtons[PLAYBACK_FILE_COUNT];
    lv_obj_t *fileIcons[PLAYBACK_FILE_COUNT];
    lv_timer_t *uiTimer;
    PlaybackState_t state;
    uint32_t selectedIndex;
    uint32_t elapsedDeciseconds;
    uint16_t waveformPhase;
    bool seeking;
} PlaybackPageValues_t;

static const PlaybackFile_t g_playbackFiles[PLAYBACK_FILE_COUNT] = {
    {"rec_0003.wav", "today 18:24", 423},
    {"rec_0002.wav", "today 17:06", 781},
    {"rec_0001.wav", "today 16:32", 94},
    {"meeting_note.wav", "yesterday 21:15", 1256},
    {"street_sound.wav", "yesterday 19:42", 368},
    {"voice_memo_07.wav", "jul 28 14:08", 917},
    {"interview_clip.wav", "jul 27 10:36", 1842},
    {"idea_rough.wav", "jul 26 23:11", 152},
    {"room_tone.wav", "jul 25 09:20", 603},
    {"test_recording.wav", "jul 24 16:48", 247},
};

static void PlaybackPageInit(void);
static void PlaybackPageDeinit(void);
static void PlaybackPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void CreatePlaybackNavigationBar(void);
static void CreatePlaybackPlayer(PlaybackPageValues_t *values);
static void CreatePlaybackFileList(PlaybackPageValues_t *values);
static lv_obj_t *CreatePlaybackControlButton(lv_obj_t *parent, const char *symbol, int32_t x, int32_t size);
static void SelectPlaybackFile(PlaybackPageValues_t *values, uint32_t fileIndex);
static void UpdatePlaybackDisplay(PlaybackPageValues_t *values);
static void UpdatePlaybackTime(PlaybackPageValues_t *values);
static void PlaybackBackButtonEventHandler(lv_event_t *event);
static void PlaybackFileButtonEventHandler(lv_event_t *event);
static void PlaybackPlayButtonEventHandler(lv_event_t *event);
static void PlaybackPreviousButtonEventHandler(lv_event_t *event);
static void PlaybackNextButtonEventHandler(lv_event_t *event);
static void PlaybackSliderEventHandler(lv_event_t *event);
static void PlaybackTimerHandler(lv_timer_t *timer);
static void PlaybackWaveformDrawHandler(lv_event_t *event);

Page_t g_recordPlaybackPage = {
    .init = PlaybackPageInit,
    .deinit = PlaybackPageDeinit,
    .msgHandler = PlaybackPageMsgHandler,
    .fullScreen = false,
};

static void PlaybackPageInit(void)
{
    PlaybackPageValues_t *values;
    lv_obj_t *background;

    values = SRAM_MALLOC(sizeof(PlaybackPageValues_t));
    memset(values, 0, sizeof(PlaybackPageValues_t));
    background = GetPageBackground();
    lv_obj_set_user_data(background, values);
    lv_obj_set_style_bg_color(background, lv_color_black(), 0);
    lv_obj_set_style_border_width(background, 0, 0);
    lv_obj_set_style_pad_all(background, 0, 0);

    CreatePlaybackNavigationBar();
    CreatePlaybackPlayer(values);
    CreatePlaybackFileList(values);
    SelectPlaybackFile(values, 0);
    values->uiTimer = lv_timer_create(PlaybackTimerHandler, PLAYBACK_TIMER_PERIOD_MS, values);
}

static void PlaybackPageDeinit(void)
{
    PlaybackPageValues_t *values;

    values = lv_obj_get_user_data(GetPageBackground());
    if (values->uiTimer != NULL) {
        lv_timer_delete(values->uiTimer);
    }
    SRAM_FREE(values);
}

static void PlaybackPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(code);
    UNUSED(data);
    UNUSED(dataLen);
}

static void CreatePlaybackNavigationBar(void)
{
    NavigationBar_t navigationBar = {
        .leftImgSrc = &img_back,
        .leftBtnCb = PlaybackBackButtonEventHandler,
        .rightImgSrc = NULL,
        .rightBtnCb = NULL,
        .middleText = "Recordings",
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

static void CreatePlaybackPlayer(PlaybackPageValues_t *values)
{
    lv_obj_t *playerCard;
    lv_obj_t *button;

    values->content = lv_obj_create(GetPageBackground());
    lv_obj_remove_style_all(values->content);
    lv_obj_set_size(values->content, lv_pct(100), lv_display_get_vertical_resolution(NULL) - STATUS_BAR_HEIGHT - NAVIGATION_BAR_HEIGHT);
    lv_obj_align(values->content, LV_ALIGN_TOP_LEFT, 0, NAVIGATION_BAR_HEIGHT);
    lv_obj_set_style_bg_color(values->content, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(values->content, LV_OPA_COVER, 0);
    lv_obj_remove_flag(values->content, LV_OBJ_FLAG_SCROLLABLE);

    playerCard = lv_obj_create(values->content);
    lv_obj_set_size(playerCard, 288, 205);
    lv_obj_align(playerCard, LV_ALIGN_TOP_MID, 0, 10);
    lv_obj_set_style_radius(playerCard, 18, 0);
    lv_obj_set_style_bg_color(playerCard, lv_color_hex(PLAYBACK_SURFACE_COLOR), 0);
    lv_obj_set_style_bg_grad_color(playerCard, lv_color_hex(0x211a38), 0);
    lv_obj_set_style_bg_grad_dir(playerCard, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_border_color(playerCard, lv_color_hex(0x332b50), 0);
    lv_obj_set_style_border_width(playerCard, 1, 0);
    lv_obj_set_style_pad_all(playerCard, 0, 0);
    lv_obj_remove_flag(playerCard, LV_OBJ_FLAG_SCROLLABLE);

    values->titleLabel = lv_label_create(playerCard);
    lv_obj_set_width(values->titleLabel, 250);
    lv_label_set_long_mode(values->titleLabel, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(values->titleLabel, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(values->titleLabel, lv_color_hex(PLAYBACK_TEXT_COLOR), 0);
    lv_obj_align(values->titleLabel, LV_ALIGN_TOP_MID, 0, 10);

    values->metaLabel = lv_label_create(playerCard);
    lv_obj_set_width(values->metaLabel, 250);
    lv_obj_set_style_text_align(values->metaLabel, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(values->metaLabel, lv_color_hex(PLAYBACK_MUTED_TEXT_COLOR), 0);
    lv_obj_align(values->metaLabel, LV_ALIGN_TOP_MID, 0, 31);

    values->waveform = lv_obj_create(playerCard);
    lv_obj_remove_style_all(values->waveform);
    lv_obj_set_size(values->waveform, 252, 60);
    lv_obj_align(values->waveform, LV_ALIGN_TOP_MID, 0, 49);
    lv_obj_remove_flag(values->waveform, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(values->waveform, PlaybackWaveformDrawHandler, LV_EVENT_DRAW_MAIN, values);

    values->progressSlider = lv_slider_create(playerCard);
    lv_obj_set_size(values->progressSlider, 240, 4);
    lv_obj_align(values->progressSlider, LV_ALIGN_TOP_MID, 0, 117);
    lv_slider_set_range(values->progressSlider, 0, 1000);
    lv_obj_set_style_bg_color(values->progressSlider, lv_color_hex(0x39334e), LV_PART_MAIN);
    lv_obj_set_style_bg_color(values->progressSlider, lv_color_hex(PLAYBACK_CYAN_COLOR), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(values->progressSlider, lv_color_white(), LV_PART_KNOB);
    lv_obj_set_style_pad_all(values->progressSlider, 4, LV_PART_KNOB);
    lv_obj_add_event_cb(values->progressSlider, PlaybackSliderEventHandler, LV_EVENT_ALL, values);

    values->timeLabel = lv_label_create(playerCard);
    lv_obj_set_width(values->timeLabel, 240);
    lv_obj_set_style_text_align(values->timeLabel, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_color(values->timeLabel, lv_color_hex(PLAYBACK_MUTED_TEXT_COLOR), 0);
    lv_obj_align(values->timeLabel, LV_ALIGN_TOP_MID, 0, 128);

    button = CreatePlaybackControlButton(playerCard, LV_SYMBOL_PREV, -66, 42);
    lv_obj_add_event_cb(button, PlaybackPreviousButtonEventHandler, LV_EVENT_CLICKED, values);
    values->playButton = CreatePlaybackControlButton(playerCard, LV_SYMBOL_PLAY, 0, 54);
    values->playIcon = lv_obj_get_child(values->playButton, 0);
    lv_obj_set_style_bg_color(values->playButton, lv_color_hex(PLAYBACK_ACCENT_COLOR), 0);
    lv_obj_set_style_shadow_width(values->playButton, 14, 0);
    lv_obj_set_style_shadow_color(values->playButton, lv_color_hex(PLAYBACK_ACCENT_COLOR), 0);
    lv_obj_set_style_shadow_opa(values->playButton, LV_OPA_30, 0);
    lv_obj_add_event_cb(values->playButton, PlaybackPlayButtonEventHandler, LV_EVENT_CLICKED, values);
    button = CreatePlaybackControlButton(playerCard, LV_SYMBOL_NEXT, 66, 42);
    lv_obj_add_event_cb(button, PlaybackNextButtonEventHandler, LV_EVENT_CLICKED, values);
}

static lv_obj_t *CreatePlaybackControlButton(lv_obj_t *parent, const char *symbol, int32_t x, int32_t size)
{
    lv_obj_t *button;
    lv_obj_t *label;

    button = lv_button_create(parent);
    lv_obj_set_size(button, size, size);
    lv_obj_align(button, LV_ALIGN_TOP_MID, x, 145 + (54 - size) / 2);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(PLAYBACK_SURFACE_LIGHT_COLOR), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x393252), LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(button, 0, 0);
    label = lv_label_create(button);
    lv_label_set_text(label, symbol);
    lv_obj_set_style_text_color(label, lv_color_hex(PLAYBACK_TEXT_COLOR), 0);
    lv_obj_center(label);
    return button;
}

static void CreatePlaybackFileList(PlaybackPageValues_t *values)
{
    lv_obj_t *heading;
    lv_obj_t *countLabel;
    lv_obj_t *list;

    heading = lv_label_create(values->content);
    lv_label_set_text(heading, "RECORDINGS");
    lv_obj_set_style_text_color(heading, lv_color_hex(PLAYBACK_TEXT_COLOR), 0);
    lv_obj_align(heading, LV_ALIGN_TOP_LEFT, 18, 226);

    countLabel = lv_label_create(values->content);
    lv_label_set_text_fmt(countLabel, "%u FILES", (unsigned int)PLAYBACK_FILE_COUNT);
    lv_obj_set_style_text_color(countLabel, lv_color_hex(PLAYBACK_MUTED_TEXT_COLOR), 0);
    lv_obj_align(countLabel, LV_ALIGN_TOP_RIGHT, -18, 226);

    list = lv_obj_create(values->content);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, 288, 137);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 247);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);

    for (uint32_t index = 0; index < PLAYBACK_FILE_COUNT; index++) {
        lv_obj_t *title;
        lv_obj_t *date;
        lv_obj_t *duration;
        uint32_t totalSeconds;

        values->fileButtons[index] = lv_button_create(list);
        lv_obj_set_size(values->fileButtons[index], 288, 41);
        lv_obj_set_pos(values->fileButtons[index], 0, (int32_t)index * 45);
        lv_obj_set_style_radius(values->fileButtons[index], 10, 0);
        lv_obj_set_style_bg_color(values->fileButtons[index], lv_color_hex(PLAYBACK_SURFACE_COLOR), 0);
        lv_obj_set_style_bg_color(values->fileButtons[index], lv_color_hex(0x30294e), LV_STATE_PRESSED);
        lv_obj_set_style_shadow_width(values->fileButtons[index], 0, 0);
        lv_obj_set_layout(values->fileButtons[index], LV_LAYOUT_NONE);
        lv_obj_add_event_cb(values->fileButtons[index], PlaybackFileButtonEventHandler, LV_EVENT_CLICKED, values);

        values->fileIcons[index] = lv_obj_create(values->fileButtons[index]);
        lv_obj_set_size(values->fileIcons[index], 28, 28);
        lv_obj_align(values->fileIcons[index], LV_ALIGN_LEFT_MID, 2, 0);
        lv_obj_set_style_radius(values->fileIcons[index], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(values->fileIcons[index], lv_color_hex(PLAYBACK_SURFACE_LIGHT_COLOR), 0);
        lv_obj_set_style_border_width(values->fileIcons[index], 0, 0);
        lv_obj_remove_flag(values->fileIcons[index], LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        title = lv_label_create(values->fileIcons[index]);
        lv_label_set_text(title, LV_SYMBOL_AUDIO);
        lv_obj_set_style_text_color(title, lv_color_hex(PLAYBACK_MUTED_TEXT_COLOR), 0);
        lv_obj_center(title);
        lv_obj_remove_flag(title, LV_OBJ_FLAG_CLICKABLE);

        title = lv_label_create(values->fileButtons[index]);
        lv_label_set_text(title, g_playbackFiles[index].name);
        lv_obj_set_style_text_color(title, lv_color_hex(PLAYBACK_TEXT_COLOR), 0);
        lv_obj_align(title, LV_ALIGN_TOP_LEFT, 39, 2);

        date = lv_label_create(values->fileButtons[index]);
        lv_label_set_text(date, g_playbackFiles[index].date);
        lv_obj_set_style_text_color(date, lv_color_hex(PLAYBACK_MUTED_TEXT_COLOR), 0);
        lv_obj_align(date, LV_ALIGN_BOTTOM_LEFT, 39, -2);

        totalSeconds = g_playbackFiles[index].durationDeciseconds / 10;
        duration = lv_label_create(values->fileButtons[index]);
        lv_label_set_text_fmt(duration, "%lu:%02lu", (unsigned long)(totalSeconds / 60), (unsigned long)(totalSeconds % 60));
        lv_obj_set_style_text_color(duration, lv_color_hex(PLAYBACK_MUTED_TEXT_COLOR), 0);
        lv_obj_align(duration, LV_ALIGN_RIGHT_MID, -4, 0);
    }
}

static void SelectPlaybackFile(PlaybackPageValues_t *values, uint32_t fileIndex)
{
    if (fileIndex >= PLAYBACK_FILE_COUNT) {
        return;
    }
    values->selectedIndex = fileIndex;
    values->elapsedDeciseconds = 0;
    values->waveformPhase = (uint16_t)(fileIndex * 41);
    values->state = PLAYBACK_STATE_STOPPED;
    UpdatePlaybackDisplay(values);
}

static void UpdatePlaybackDisplay(PlaybackPageValues_t *values)
{
    const PlaybackFile_t *file;
    uint32_t totalSeconds;

    file = &g_playbackFiles[values->selectedIndex];
    totalSeconds = file->durationDeciseconds / 10;
    lv_label_set_text(values->titleLabel, file->name);
    lv_label_set_text_fmt(values->metaLabel, "WAV   " LV_SYMBOL_BULLET "   48 KHZ   " LV_SYMBOL_BULLET "   %lu:%02lu", (unsigned long)(totalSeconds / 60), (unsigned long)(totalSeconds % 60));
    if (values->state == PLAYBACK_STATE_PLAYING) {
        lv_label_set_text(values->playIcon, LV_SYMBOL_PAUSE);
    } else {
        lv_label_set_text(values->playIcon, LV_SYMBOL_PLAY);
    }

    for (uint32_t index = 0; index < PLAYBACK_FILE_COUNT; index++) {
        if (index == values->selectedIndex) {
            lv_obj_set_style_bg_color(values->fileButtons[index], lv_color_hex(0x292143), 0);
            lv_obj_set_style_border_color(values->fileButtons[index], lv_color_hex(PLAYBACK_ACCENT_COLOR), 0);
            lv_obj_set_style_border_width(values->fileButtons[index], 1, 0);
            lv_obj_set_style_bg_color(values->fileIcons[index], lv_color_hex(PLAYBACK_ACCENT_COLOR), 0);
        } else {
            lv_obj_set_style_bg_color(values->fileButtons[index], lv_color_hex(PLAYBACK_SURFACE_COLOR), 0);
            lv_obj_set_style_border_width(values->fileButtons[index], 0, 0);
            lv_obj_set_style_bg_color(values->fileIcons[index], lv_color_hex(PLAYBACK_SURFACE_LIGHT_COLOR), 0);
        }
    }
    UpdatePlaybackTime(values);
    lv_obj_invalidate(values->waveform);
}

static void UpdatePlaybackTime(PlaybackPageValues_t *values)
{
    const PlaybackFile_t *file;
    uint32_t elapsedSeconds;
    uint32_t totalSeconds;
    int32_t progress;

    file = &g_playbackFiles[values->selectedIndex];
    elapsedSeconds = values->elapsedDeciseconds / 10;
    totalSeconds = file->durationDeciseconds / 10;
    progress = (int32_t)(values->elapsedDeciseconds * 1000 / file->durationDeciseconds);
    if (progress > 1000) {
        progress = 1000;
    }
    if (!values->seeking) {
        lv_slider_set_value(values->progressSlider, progress, LV_ANIM_OFF);
    }
    lv_label_set_text_fmt(values->timeLabel, "%lu:%02lu  /  %lu:%02lu", (unsigned long)(elapsedSeconds / 60), (unsigned long)(elapsedSeconds % 60), (unsigned long)(totalSeconds / 60), (unsigned long)(totalSeconds % 60));
}

static void PlaybackBackButtonEventHandler(lv_event_t *event)
{
    lv_event_code_t eventCode;

    eventCode = lv_event_get_code(event);
    if (eventCode == LV_EVENT_CLICKED) {
        EnterPreviousPage();
    }
}

static void PlaybackFileButtonEventHandler(lv_event_t *event)
{
    PlaybackPageValues_t *values;
    lv_obj_t *target;

    values = lv_event_get_user_data(event);
    target = lv_event_get_target(event);
    for (uint32_t index = 0; index < PLAYBACK_FILE_COUNT; index++) {
        if (target == values->fileButtons[index]) {
            SelectPlaybackFile(values, index);
            return;
        }
    }
}

static void PlaybackPlayButtonEventHandler(lv_event_t *event)
{
    PlaybackPageValues_t *values;
    const PlaybackFile_t *file;

    values = lv_event_get_user_data(event);
    file = &g_playbackFiles[values->selectedIndex];
    if (values->state == PLAYBACK_STATE_PLAYING) {
        values->state = PLAYBACK_STATE_PAUSED;
    } else {
        if (values->elapsedDeciseconds >= file->durationDeciseconds) {
            values->elapsedDeciseconds = 0;
        }
        values->state = PLAYBACK_STATE_PLAYING;
    }
    UpdatePlaybackDisplay(values);
}

static void PlaybackPreviousButtonEventHandler(lv_event_t *event)
{
    PlaybackPageValues_t *values;
    uint32_t fileIndex;

    values = lv_event_get_user_data(event);
    fileIndex = values->selectedIndex;
    if (fileIndex == 0) {
        fileIndex = PLAYBACK_FILE_COUNT - 1;
    } else {
        fileIndex--;
    }
    SelectPlaybackFile(values, fileIndex);
}

static void PlaybackNextButtonEventHandler(lv_event_t *event)
{
    PlaybackPageValues_t *values;
    uint32_t fileIndex;

    values = lv_event_get_user_data(event);
    fileIndex = (values->selectedIndex + 1) % PLAYBACK_FILE_COUNT;
    SelectPlaybackFile(values, fileIndex);
}

static void PlaybackSliderEventHandler(lv_event_t *event)
{
    PlaybackPageValues_t *values;
    const PlaybackFile_t *file;
    lv_event_code_t eventCode;
    int32_t progress;

    values = lv_event_get_user_data(event);
    eventCode = lv_event_get_code(event);
    if (eventCode == LV_EVENT_PRESSED) {
        values->seeking = true;
        return;
    }
    if ((eventCode == LV_EVENT_VALUE_CHANGED) && values->seeking) {
        file = &g_playbackFiles[values->selectedIndex];
        progress = lv_slider_get_value(values->progressSlider);
        values->elapsedDeciseconds = (uint32_t)((uint64_t)progress * file->durationDeciseconds / 1000);
        UpdatePlaybackTime(values);
        lv_obj_invalidate(values->waveform);
        return;
    }
    if (eventCode == LV_EVENT_RELEASED) {
        values->seeking = false;
    } else if (eventCode == LV_EVENT_PRESS_LOST) {
        values->seeking = false;
    }
}

static void PlaybackTimerHandler(lv_timer_t *timer)
{
    PlaybackPageValues_t *values;
    const PlaybackFile_t *file;
    bool playbackEnded;

    values = lv_timer_get_user_data(timer);
    playbackEnded = false;
    if ((values->state == PLAYBACK_STATE_PLAYING) && !values->seeking) {
        file = &g_playbackFiles[values->selectedIndex];
        values->elapsedDeciseconds++;
        values->waveformPhase = (values->waveformPhase + 5) % 360;
        if (values->elapsedDeciseconds >= file->durationDeciseconds) {
            values->elapsedDeciseconds = file->durationDeciseconds;
            values->state = PLAYBACK_STATE_STOPPED;
            playbackEnded = true;
        }
    }
    if (playbackEnded) {
        UpdatePlaybackDisplay(values);
    } else {
        UpdatePlaybackTime(values);
        lv_obj_invalidate(values->waveform);
    }
}

static void PlaybackWaveformDrawHandler(lv_event_t *event)
{
    PlaybackPageValues_t *values;
    const PlaybackFile_t *file;
    lv_obj_t *object;
    lv_layer_t *layer;
    lv_area_t coordinates;
    lv_draw_line_dsc_t line;
    int32_t centerY;
    int32_t objectWidth;
    uint32_t playbackIndex;

    values = lv_event_get_user_data(event);
    file = &g_playbackFiles[values->selectedIndex];
    object = lv_event_get_target(event);
    layer = lv_event_get_layer(event);
    lv_obj_get_coords(object, &coordinates);
    objectWidth = lv_obj_get_width(object);
    centerY = coordinates.y1 + lv_obj_get_height(object) / 2;
    playbackIndex = values->elapsedDeciseconds * PLAYBACK_WAVEFORM_BAR_COUNT / file->durationDeciseconds;

    lv_draw_line_dsc_init(&line);
    line.width = 3;
    line.round_start = true;
    line.round_end = true;
    line.opa = LV_OPA_COVER;
    for (uint32_t index = 0; index < PLAYBACK_WAVEFORM_BAR_COUNT; index++) {
        int32_t angle;
        int32_t wave;
        int32_t height;
        int32_t x;
        uint8_t mixRatio;

        angle = (int32_t)index * 39 + (int32_t)values->selectedIndex * 73 + values->waveformPhase;
        wave = lv_trigo_sin((int16_t)angle);
        if (wave < 0) {
            wave = -wave;
        }
        height = 4 + wave * 22 / LV_TRIGO_SIN_MAX;
        x = coordinates.x1 + 2 + (int32_t)index * (objectWidth - 4) / (PLAYBACK_WAVEFORM_BAR_COUNT - 1);
        mixRatio = (uint8_t)(index * 255 / (PLAYBACK_WAVEFORM_BAR_COUNT - 1));
        if (index <= playbackIndex) {
            line.color = lv_color_mix(lv_color_hex(PLAYBACK_ACCENT_COLOR), lv_color_hex(PLAYBACK_CYAN_COLOR), mixRatio);
        } else {
            line.color = lv_color_hex(0x514a68);
        }
        line.p1.x = x;
        line.p1.y = centerY - height;
        line.p2.x = x;
        line.p2.y = centerY + height;
        lv_draw_line(layer, &line);
    }
}
