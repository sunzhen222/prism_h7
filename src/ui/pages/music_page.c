#include "page.h"

#include <stdio.h>
#include <string.h>

#include "background_task.h"
#include "bmp_image.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "navigation_bar.h"
#include "status_bar.h"
#include "user_memory.h"
#include "user_utils.h"

#ifndef SIMULATOR
#include "ff.h"
#include "user_fs.h"
#endif

#define MUSIC_TRACK_MAX          8
#define MUSIC_PATH_LENGTH        266
#define MUSIC_TITLE_LENGTH       64
#define MUSIC_INFO_LENGTH        48
#define MUSIC_SPECTRUM_BAR_COUNT 40
#define MUSIC_LIST_TOP           435
#define MUSIC_LIST_ROW_HEIGHT    54
#define MUSIC_COVER_WIDTH        144
#define MUSIC_COVER_HEIGHT       144
#define MUSIC_COVER_DATA_BYTES   (MUSIC_COVER_WIDTH * MUSIC_COVER_HEIGHT * 3)

#ifdef SIMULATOR
#define MUSIC_COVER_PATH SIMULATOR_UDISK_DIR "/music_cover.bmp"
#else
#define MUSIC_COVER_PATH "0:/music_cover.bmp"
#endif

typedef struct {
    char path[MUSIC_PATH_LENGTH];
    char title[MUSIC_TITLE_LENGTH];
    char artist[MUSIC_INFO_LENGTH];
    char album[MUSIC_INFO_LENGTH];
    uint32_t durationSeconds;
} MusicTrack_t;

typedef struct {
    lv_obj_t *viewport;
    lv_obj_t *content;
    lv_obj_t *spectrum;
    lv_obj_t *titleLabel;
    lv_obj_t *infoLabel;
    lv_obj_t *playLabel;
    lv_obj_t *slider;
    lv_obj_t *timeLabel;
    lv_obj_t *albumImage;
    lv_timer_t *animationTimer;
    lv_image_dsc_t albumImageDsc;
    uint8_t *albumImageData;
    MusicTrack_t tracks[MUSIC_TRACK_MAX];
    uint32_t trackCount;
    uint32_t currentTrack;
    uint32_t elapsedDeciseconds;
    uint16_t spectrumPhase;
    bool playing;
} MusicPageValues_t;

static void MusicPageInit(void);
static void MusicPageDeinit(void);
static void MusicPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void LoadTracks(MusicPageValues_t *values);
static void UpdateTrackDisplay(MusicPageValues_t *values);
static void CreatePlayer(MusicPageValues_t *values);
static void CreateTrackList(MusicPageValues_t *values);
static lv_obj_t *CreateControlButton(lv_obj_t *parent, const char *symbol,
                                     int32_t x);
static void StartCurrentTrack(MusicPageValues_t *values);
static void SelectAdjacentTrack(MusicPageValues_t *values, bool next);
static void PlayButtonHandler(lv_event_t *event);
static void PreviousButtonHandler(lv_event_t *event);
static void NextButtonHandler(lv_event_t *event);
static void TrackButtonHandler(lv_event_t *event);
static void AllTracksHandler(lv_event_t *event);
static void SliderHandler(lv_event_t *event);
static void AnimationTimerHandler(lv_timer_t *timer);
static void SpectrumDrawHandler(lv_event_t *event);
static void UpdateTimeLabel(MusicPageValues_t *values);

#ifndef SIMULATOR
static void SetTrackFallback(MusicTrack_t *track);
static void ReadTrackMetadata(MusicTrack_t *track);
static uint32_t DecodeSyncSafe(const uint8_t *bytes);
static uint32_t DecodeBigEndian(const uint8_t *bytes);
static void DecodeId3Text(const uint8_t *data, uint32_t dataLength,
                          char *text, size_t textLength);
#endif

Page_t g_musicPage = {
    .init = MusicPageInit,
    .deinit = MusicPageDeinit,
    .msgHandler = MusicPageMsgHandler,
    .fullScreen = false,
};

static void MusicPageInit(void)
{
    MusicPageValues_t *values;
    int32_t contentHeight;
    int32_t viewportHeight;

    values = SRAM_MALLOC(sizeof(MusicPageValues_t));
    memset(values, 0, sizeof(MusicPageValues_t));
    lv_obj_set_user_data(GetPageBackground(), values);

    CreateGeneralNavigationBar();
    LoadTracks(values);

    values->viewport = lv_obj_create(GetPageBackground());
    lv_obj_remove_style_all(values->viewport);
    viewportHeight = lv_display_get_vertical_resolution(NULL) -
                     STATUS_BAR_HEIGHT - NAVIGATION_BAR_HEIGHT;
    lv_obj_set_size(values->viewport, lv_pct(100), viewportHeight);
    lv_obj_align(values->viewport, LV_ALIGN_TOP_LEFT, 0,
                 NAVIGATION_BAR_HEIGHT);
    lv_obj_set_scroll_dir(values->viewport, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(values->viewport, LV_SCROLLBAR_MODE_OFF);

    contentHeight = MUSIC_LIST_TOP +
                    (int32_t)values->trackCount * MUSIC_LIST_ROW_HEIGHT + 16;
    if (contentHeight < 680) {
        contentHeight = 680;
    }
    values->content = lv_obj_create(values->viewport);
    lv_obj_remove_style_all(values->content);
    lv_obj_set_size(values->content, lv_pct(100), contentHeight);
    lv_obj_align(values->content, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_remove_flag(values->content, LV_OBJ_FLAG_SCROLLABLE);

    CreatePlayer(values);
    CreateTrackList(values);
    values->animationTimer = lv_timer_create(AnimationTimerHandler, 100,
                             values);
}

static void MusicPageDeinit(void)
{
    MusicPageValues_t *values;

    values = lv_obj_get_user_data(GetPageBackground());
    if (values->animationTimer != NULL) {
        lv_timer_delete(values->animationTimer);
    }
    if (values->albumImageData != NULL) {
        lv_image_set_src(values->albumImage, NULL);
        lv_image_cache_drop(&values->albumImageDsc);
        EXT_FREE(values->albumImageData);
    }
    SRAM_FREE(values);
}

static void MusicPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(code);
    UNUSED(data);
    UNUSED(dataLen);
}

static void LoadTracks(MusicPageValues_t *values)
{
#ifdef SIMULATOR
    static const MusicTrack_t demoTracks[] = {
        {"demo/cloud.mp3", "Clouds", "LVGL", "Night Drive", 215},
        {"demo/sea.mp3", "Ocean Waves", "The Pocket Band", "Blue", 188},
        {"demo/road.mp3", "Long Road", "Cipher Node", "Signals", 242},
        {"demo/light.mp3", "City Lights", "LVGL", "Night Drive", 196},
        {"demo/home.mp3", "Coming Home", "The Pocket Band", "Blue", 221},
    };

    values->trackCount = sizeof(demoTracks) / sizeof(demoTracks[0]);
    memcpy(values->tracks, demoTracks, sizeof(demoTracks));
#else
    char (*filePaths)[FF_LFN_BUF + 10];
    uint32_t lowerCount;
    uint32_t upperCount;
    uint32_t remainingCount;
    int32_t findResult;

    filePaths = SRAM_MALLOC(sizeof(*filePaths) * MUSIC_TRACK_MAX);
    lowerCount = 0;
    findResult = FindSuffixFiles("0:", ".mp3",
                                 filePaths,
                                 &lowerCount, MUSIC_TRACK_MAX);
    if (findResult != 0) {
        lowerCount = 0;
    }
    values->trackCount = lowerCount;
    remainingCount = MUSIC_TRACK_MAX - values->trackCount;
    if (remainingCount > 0) {
        upperCount = 0;
        findResult = FindSuffixFiles("0:", ".MP3",
                                     &filePaths[values->trackCount],
                                     &upperCount, remainingCount);
        if (findResult == 0) {
            values->trackCount += upperCount;
        }
    }
    for (uint32_t index = 0; index < values->trackCount; index++) {
        snprintf(values->tracks[index].path,
                 sizeof(values->tracks[index].path), "%s", filePaths[index]);
        SetTrackFallback(&values->tracks[index]);
        ReadTrackMetadata(&values->tracks[index]);
    }
    SRAM_FREE(filePaths);
#endif

    if (values->trackCount == 0) {
        strcpy(values->tracks[0].path, "");
        strcpy(values->tracks[0].title, "No MP3 files");
        strcpy(values->tracks[0].artist, "Insert an SD card");
        strcpy(values->tracks[0].album, "Unknown album");
        values->trackCount = 1;
    }
}

#ifndef SIMULATOR
static void SetTrackFallback(MusicTrack_t *track)
{
    const char *fileName;
    const char *slash;
    size_t titleLength;

    slash = strrchr(track->path, '/');
    if (slash == NULL) {
        slash = strrchr(track->path, ':');
    }
    fileName = slash == NULL ? track->path : slash + 1;
    snprintf(track->title, sizeof(track->title), "%s", fileName);
    titleLength = strlen(track->title);
    if ((titleLength > 4) && (track->title[titleLength - 4] == '.')) {
        track->title[titleLength - 4] = '\0';
    }
    strcpy(track->artist, "Unknown artist");
    strcpy(track->album, "Unknown album");
}
#endif

static void CreatePlayer(MusicPageValues_t *values)
{
    lv_obj_t *button;
    lv_obj_t *handle;
    lv_obj_t *handleLine;

    values->titleLabel = lv_label_create(values->content);
    lv_obj_set_width(values->titleLabel, 280);
    lv_obj_set_style_text_align(values->titleLabel, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(values->titleLabel, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_align(values->titleLabel, LV_ALIGN_TOP_MID, 0, 8);

    values->infoLabel = lv_label_create(values->content);
    lv_obj_set_width(values->infoLabel, 280);
    lv_obj_set_style_text_align(values->infoLabel, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(values->infoLabel, lv_color_hex(0x8a86b8), 0);
    lv_label_set_long_mode(values->infoLabel, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_align(values->infoLabel, LV_ALIGN_TOP_MID, 0, 31);

    values->spectrum = lv_obj_create(values->content);
    lv_obj_remove_style_all(values->spectrum);
    lv_obj_set_size(values->spectrum, 220, 220);
    lv_obj_align(values->spectrum, LV_ALIGN_TOP_MID, 0, 49);
    lv_obj_remove_flag(values->spectrum, LV_OBJ_FLAG_SCROLLABLE |
                       LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(values->spectrum, SpectrumDrawHandler,
                        LV_EVENT_DRAW_MAIN, values);

    values->albumImageData = EXT_MALLOC(MUSIC_COVER_DATA_BYTES);
    BmpLoadCenteredRgb565A8(MUSIC_COVER_PATH, MUSIC_COVER_WIDTH,
                            MUSIC_COVER_HEIGHT, values->albumImageData);
    memset(&values->albumImageDsc, 0, sizeof(values->albumImageDsc));
    values->albumImageDsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    values->albumImageDsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
    values->albumImageDsc.header.w = MUSIC_COVER_WIDTH;
    values->albumImageDsc.header.h = MUSIC_COVER_HEIGHT;
    values->albumImageDsc.header.stride = MUSIC_COVER_WIDTH * 2;
    values->albumImageDsc.data_size = MUSIC_COVER_DATA_BYTES;
    values->albumImageDsc.data = (const uint8_t *)values->albumImageData;

    values->albumImage = lv_image_create(values->spectrum);
    lv_image_set_src(values->albumImage, &values->albumImageDsc);
    lv_obj_center(values->albumImage);

    button = CreateControlButton(values->content, LV_SYMBOL_PREV, -72);
    lv_obj_add_event_cb(button, PreviousButtonHandler, LV_EVENT_CLICKED,
                        values);
    button = CreateControlButton(values->content, LV_SYMBOL_PLAY, 0);
    values->playLabel = lv_obj_get_child(button, 0);
    lv_obj_add_event_cb(button, PlayButtonHandler, LV_EVENT_CLICKED, values);
    button = CreateControlButton(values->content, LV_SYMBOL_NEXT, 72);
    lv_obj_add_event_cb(button, NextButtonHandler, LV_EVENT_CLICKED, values);

    values->slider = lv_slider_create(values->content);
    lv_obj_set_size(values->slider, 244, 5);
    lv_obj_align(values->slider, LV_ALIGN_TOP_MID, 0, 337);
    lv_slider_set_range(values->slider, 0, 1000);
    lv_obj_set_style_bg_color(values->slider, lv_color_hex(0x34304e),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_color(values->slider, lv_color_hex(0x7b61ff),
                              LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(values->slider, lv_color_white(), LV_PART_KNOB);
    lv_obj_set_style_pad_all(values->slider, 4, LV_PART_KNOB);
    lv_obj_add_event_cb(values->slider, SliderHandler,
                        LV_EVENT_VALUE_CHANGED, values);

    values->timeLabel = lv_label_create(values->content);
    lv_obj_set_width(values->timeLabel, 244);
    lv_obj_set_style_text_align(values->timeLabel, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_color(values->timeLabel, lv_color_hex(0x8a86b8), 0);
    lv_obj_align(values->timeLabel, LV_ALIGN_TOP_MID, 0, 352);

    handle = lv_obj_create(values->content);
    lv_obj_remove_style_all(handle);
    lv_obj_set_size(handle, 160, 52);
    lv_obj_align(values->content, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_align(handle, LV_ALIGN_TOP_MID, 0, 377);
    lv_obj_add_flag(handle, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(handle, AllTracksHandler, LV_EVENT_CLICKED, values);

    button = lv_label_create(handle);
    lv_label_set_text(button, "ALL TRACKS");
    lv_obj_set_style_text_color(button, lv_color_hex(0x8a86b8), 0);
    lv_obj_align(button, LV_ALIGN_TOP_MID, 0, 6);

    handleLine = lv_obj_create(handle);
    lv_obj_set_size(handleLine, 28, 3);
    lv_obj_set_style_radius(handleLine, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(handleLine, 0, 0);
    lv_obj_set_style_bg_color(handleLine, lv_color_hex(0x8a86b8), 0);
    lv_obj_align(handleLine, LV_ALIGN_TOP_MID, 0, 29);

    UpdateTrackDisplay(values);
}

static lv_obj_t *CreateControlButton(lv_obj_t *parent, const char *symbol,
                                     int32_t x)
{
    lv_obj_t *button;
    lv_obj_t *label;

    button = lv_button_create(parent);
    lv_obj_set_size(button, 52, 52);
    lv_obj_align(button, LV_ALIGN_TOP_MID, x, 272);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x292542), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x7b61ff),
                              LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(button, 0, 0);
    label = lv_label_create(button);
    lv_label_set_text(label, symbol);
    lv_obj_center(label);
    return button;
}

static void CreateTrackList(MusicPageValues_t *values)
{
    lv_obj_t *heading;

    heading = lv_label_create(values->content);
    lv_label_set_text(heading, "ALL TRACKS");
    lv_obj_align(heading, LV_ALIGN_TOP_LEFT, 20, MUSIC_LIST_TOP);

    for (uint32_t index = 0; index < values->trackCount; index++) {
        lv_obj_t *button;
        lv_obj_t *title;
        lv_obj_t *info;

        button = lv_button_create(values->content);
        lv_obj_set_size(button, 280, MUSIC_LIST_ROW_HEIGHT - 6);
        lv_obj_align(button, LV_ALIGN_TOP_MID, 0,
                     MUSIC_LIST_TOP + 24 +
                     (int32_t)index * MUSIC_LIST_ROW_HEIGHT);
        lv_obj_set_layout(button, LV_LAYOUT_NONE);
        lv_obj_set_style_radius(button, 8, 0);
        lv_obj_set_style_bg_color(button, lv_color_hex(0x181525), 0);
        lv_obj_set_style_bg_color(button, lv_color_hex(0x30294e),
                                  LV_STATE_PRESSED);
        lv_obj_set_style_shadow_width(button, 0, 0);
        lv_obj_add_event_cb(button, TrackButtonHandler, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)index);

        title = lv_label_create(button);
        lv_obj_set_width(title, 232);
        lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
        lv_label_set_text(title, values->tracks[index].title);
        lv_obj_align(title, LV_ALIGN_TOP_LEFT, 4, 2);

        info = lv_label_create(button);
        lv_obj_set_width(info, 232);
        lv_label_set_long_mode(info, LV_LABEL_LONG_DOT);
        lv_label_set_text_fmt(info, "%s - %s", values->tracks[index].artist,
                              values->tracks[index].album);
        lv_obj_set_style_text_color(info, lv_color_hex(0x8a86b8), 0);
        lv_obj_align(info, LV_ALIGN_BOTTOM_LEFT, 4, -2);

        info = lv_label_create(button);
        lv_label_set_text(info, LV_SYMBOL_PLAY);
        lv_obj_set_style_text_color(info, lv_color_hex(0x7b61ff), 0);
        lv_obj_align(info, LV_ALIGN_RIGHT_MID, -2, 0);
    }
}

static void UpdateTrackDisplay(MusicPageValues_t *values)
{
    MusicTrack_t *track;

    track = &values->tracks[values->currentTrack];
    lv_label_set_text(values->titleLabel, track->title);
    lv_label_set_text_fmt(values->infoLabel, "%s  /  %s", track->artist,
                          track->album);
    values->elapsedDeciseconds = 0;
    lv_slider_set_value(values->slider, 0, LV_ANIM_OFF);
    UpdateTimeLabel(values);
}

static void StartCurrentTrack(MusicPageValues_t *values)
{
    MusicTrack_t *track;
    bool sent;

    track = &values->tracks[values->currentTrack];
    if (track->path[0] == '\0') {
        return;
    }
    sent = SendBackgroundMp3Play(track->path);
    if (!sent) {
        return;
    }
    values->playing = true;
    lv_label_set_text(values->playLabel, LV_SYMBOL_PAUSE);
}

static void SelectAdjacentTrack(MusicPageValues_t *values, bool next)
{
    if (values->trackCount == 0) {
        return;
    }
    if (next) {
        values->currentTrack = (values->currentTrack + 1) % values->trackCount;
    } else if (values->currentTrack == 0) {
        values->currentTrack = values->trackCount - 1;
    } else {
        values->currentTrack--;
    }
    UpdateTrackDisplay(values);
    StartCurrentTrack(values);
}

static void PlayButtonHandler(lv_event_t *event)
{
    MusicPageValues_t *values;

    values = lv_event_get_user_data(event);
    if (!values->playing) {
        if (values->elapsedDeciseconds == 0) {
            StartCurrentTrack(values);
        } else {
            BackgroundMp3Resume();
            values->playing = true;
            lv_label_set_text(values->playLabel, LV_SYMBOL_PAUSE);
        }
    } else {
        BackgroundMp3Pause();
        values->playing = false;
        lv_label_set_text(values->playLabel, LV_SYMBOL_PLAY);
    }
}

static void PreviousButtonHandler(lv_event_t *event)
{
    MusicPageValues_t *values;

    values = lv_event_get_user_data(event);
    SelectAdjacentTrack(values, false);
}

static void NextButtonHandler(lv_event_t *event)
{
    MusicPageValues_t *values;

    values = lv_event_get_user_data(event);
    SelectAdjacentTrack(values, true);
}

static void TrackButtonHandler(lv_event_t *event)
{
    MusicPageValues_t *values;
    uint32_t trackIndex;

    values = lv_obj_get_user_data(GetPageBackground());
    trackIndex = (uint32_t)(uintptr_t)lv_event_get_user_data(event);
    if (trackIndex >= values->trackCount) {
        return;
    }
    values->currentTrack = trackIndex;
    UpdateTrackDisplay(values);
    StartCurrentTrack(values);
    lv_obj_scroll_to_y(values->viewport, 0, LV_ANIM_ON);
}

static void AllTracksHandler(lv_event_t *event)
{
    MusicPageValues_t *values;

    values = lv_event_get_user_data(event);
    lv_obj_scroll_to_y(values->viewport, MUSIC_LIST_TOP - 18, LV_ANIM_ON);
}

static void SliderHandler(lv_event_t *event)
{
    MusicPageValues_t *values;
    MusicTrack_t *track;
    int32_t sliderValue;

    values = lv_event_get_user_data(event);
    track = &values->tracks[values->currentTrack];
    sliderValue = lv_slider_get_value(values->slider);
    if (track->durationSeconds > 0) {
        values->elapsedDeciseconds =
            (uint32_t)sliderValue * track->durationSeconds / 100;
    }
    UpdateTimeLabel(values);
}

static void AnimationTimerHandler(lv_timer_t *timer)
{
    MusicPageValues_t *values;
    MusicTrack_t *track;
    uint32_t totalDeciseconds;
    int32_t sliderValue;

    values = lv_timer_get_user_data(timer);
    if (!values->playing) {
        return;
    }
    values->spectrumPhase = (values->spectrumPhase + 9) % 360;
    lv_obj_invalidate(values->spectrum);

    track = &values->tracks[values->currentTrack];
    if (track->durationSeconds == 0) {
        return;
    }
    totalDeciseconds = track->durationSeconds * 10;
    values->elapsedDeciseconds++;
    if (values->elapsedDeciseconds >= totalDeciseconds) {
        SelectAdjacentTrack(values, true);
        return;
    }
    sliderValue = (int32_t)(values->elapsedDeciseconds * 1000 /
                            totalDeciseconds);
    lv_slider_set_value(values->slider, sliderValue, LV_ANIM_OFF);
    UpdateTimeLabel(values);
}

static void SpectrumDrawHandler(lv_event_t *event)
{
    MusicPageValues_t *values;
    lv_obj_t *object;
    lv_layer_t *layer;
    lv_area_t coordinates;
    lv_point_t center;
    lv_draw_line_dsc_t line;

    values = lv_event_get_user_data(event);
    object = lv_event_get_target(event);
    layer = lv_event_get_layer(event);
    lv_obj_get_coords(object, &coordinates);
    center.x = coordinates.x1 + lv_obj_get_width(object) / 2;
    center.y = coordinates.y1 + lv_obj_get_height(object) / 2;

    lv_draw_line_dsc_init(&line);
    line.width = 3;
    line.round_start = true;
    line.round_end = true;
    for (uint32_t index = 0; index < MUSIC_SPECTRUM_BAR_COUNT; index++) {
        int32_t angle;
        int32_t wave;
        int32_t innerRadius;
        int32_t outerRadius;

        angle = (int32_t)index * 360 / MUSIC_SPECTRUM_BAR_COUNT;
        wave = lv_trigo_sin((int16_t)(angle * 3 + values->spectrumPhase));
        wave = (wave + LV_TRIGO_SIN_MAX) * 12 /
               (LV_TRIGO_SIN_MAX * 2);
        innerRadius = 91;
        outerRadius = innerRadius + 5 + wave;
        line.p1.x = center.x +
                    (lv_trigo_cos((int16_t)angle) * innerRadius >>
                     LV_TRIGO_SHIFT);
        line.p1.y = center.y +
                    (lv_trigo_sin((int16_t)angle) * innerRadius >>
                     LV_TRIGO_SHIFT);
        line.p2.x = center.x +
                    (lv_trigo_cos((int16_t)angle) * outerRadius >>
                     LV_TRIGO_SHIFT);
        line.p2.y = center.y +
                    (lv_trigo_sin((int16_t)angle) * outerRadius >>
                     LV_TRIGO_SHIFT);
        line.color = lv_color_mix(lv_color_hex(0xa666f1),
                                  lv_color_hex(0x569af8),
                                  (uint8_t)(index * 255 /
                                            MUSIC_SPECTRUM_BAR_COUNT));
        lv_draw_line(layer, &line);
    }
}

static void UpdateTimeLabel(MusicPageValues_t *values)
{
    MusicTrack_t *track;
    uint32_t elapsedSeconds;

    track = &values->tracks[values->currentTrack];
    elapsedSeconds = values->elapsedDeciseconds / 10;
    if (track->durationSeconds > 0) {
        lv_label_set_text_fmt(values->timeLabel,
                              "%lu:%02lu / %lu:%02lu",
                              (unsigned long)(elapsedSeconds / 60),
                              (unsigned long)(elapsedSeconds % 60),
                              (unsigned long)(track->durationSeconds / 60),
                              (unsigned long)(track->durationSeconds % 60));
    } else {
        lv_label_set_text_fmt(values->timeLabel, "%lu:%02lu / --:--",
                              (unsigned long)(elapsedSeconds / 60),
                              (unsigned long)(elapsedSeconds % 60));
    }
}

#ifndef SIMULATOR
static void ReadTrackMetadata(MusicTrack_t *track)
{
    FIL file;
    FRESULT fileResult;
    UINT readBytes;
    uint8_t header[10];
    uint8_t textData[128];
    uint32_t tagSize;
    uint32_t offset;
    uint8_t version;
    bool id3Header;

    fileResult = f_open(&file, track->path, FA_READ);
    if (fileResult != FR_OK) {
        return;
    }
    fileResult = f_read(&file, header, sizeof(header), &readBytes);
    id3Header = false;
    if ((fileResult == FR_OK) && (readBytes == sizeof(header))) {
        id3Header = memcmp(header, "ID3", 3) == 0;
    }
    if ((fileResult != FR_OK) || (readBytes != sizeof(header)) ||
            !id3Header) {
        f_close(&file);
        return;
    }

    version = header[3];
    tagSize = DecodeSyncSafe(&header[6]);
    offset = 10;
    while ((offset + 10 <= tagSize + 10) && (offset < 65536)) {
        uint32_t frameSize;
        char *destination;
        size_t destinationLength;
        bool titleFrame;
        bool artistFrame;
        bool albumFrame;

        fileResult = f_lseek(&file, offset);
        if (fileResult != FR_OK) {
            break;
        }
        fileResult = f_read(&file, header, sizeof(header), &readBytes);
        if ((fileResult != FR_OK) || (readBytes != sizeof(header)) ||
                (header[0] == 0)) {
            break;
        }
        if (version == 4) {
            frameSize = DecodeSyncSafe(&header[4]);
        } else {
            frameSize = DecodeBigEndian(&header[4]);
        }
        if (frameSize == 0) {
            break;
        }
        destination = NULL;
        destinationLength = 0;
        titleFrame = memcmp(header, "TIT2", 4) == 0;
        artistFrame = memcmp(header, "TPE1", 4) == 0;
        albumFrame = memcmp(header, "TALB", 4) == 0;
        if (titleFrame) {
            destination = track->title;
            destinationLength = sizeof(track->title);
        } else if (artistFrame) {
            destination = track->artist;
            destinationLength = sizeof(track->artist);
        } else if (albumFrame) {
            destination = track->album;
            destinationLength = sizeof(track->album);
        }
        if (destination != NULL) {
            uint32_t textLength;

            textLength = frameSize;
            if (textLength > sizeof(textData)) {
                textLength = sizeof(textData);
            }
            fileResult = f_read(&file, textData, textLength, &readBytes);
            if ((fileResult == FR_OK) && (readBytes == textLength)) {
                DecodeId3Text(textData, textLength, destination,
                              destinationLength);
            }
        }
        offset += 10 + frameSize;
    }
    f_close(&file);
}

static uint32_t DecodeSyncSafe(const uint8_t *bytes)
{
    return ((uint32_t)(bytes[0] & 0x7f) << 21) |
           ((uint32_t)(bytes[1] & 0x7f) << 14) |
           ((uint32_t)(bytes[2] & 0x7f) << 7) |
           (uint32_t)(bytes[3] & 0x7f);
}

static uint32_t DecodeBigEndian(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) | (uint32_t)bytes[3];
}

static void DecodeId3Text(const uint8_t *data, uint32_t dataLength,
                          char *text, size_t textLength)
{
    uint32_t sourceIndex;
    size_t destinationIndex;
    bool highByteFirst;

    if ((dataLength < 2) || (textLength == 0)) {
        return;
    }
    destinationIndex = 0;
    if ((data[0] == 0) || (data[0] == 3)) {
        sourceIndex = 1;
        while ((sourceIndex < dataLength) &&
                (destinationIndex + 1 < textLength) &&
                (data[sourceIndex] != 0)) {
            text[destinationIndex++] = (char)data[sourceIndex++];
        }
    } else {
        sourceIndex = 1;
        highByteFirst = data[0] == 2;
        if ((dataLength >= 3) && (data[1] == 0xff) && (data[2] == 0xfe)) {
            sourceIndex = 3;
            highByteFirst = false;
        } else if ((dataLength >= 3) && (data[1] == 0xfe) &&
                   (data[2] == 0xff)) {
            sourceIndex = 3;
            highByteFirst = true;
        }
        while ((sourceIndex + 1 < dataLength) &&
                (destinationIndex + 1 < textLength)) {
            uint8_t character;

            character = highByteFirst ? data[sourceIndex + 1] :
                        data[sourceIndex];
            if (character == 0) {
                break;
            }
            text[destinationIndex++] = (char)character;
            sourceIndex += 2;
        }
    }
    text[destinationIndex] = '\0';
}
#endif
