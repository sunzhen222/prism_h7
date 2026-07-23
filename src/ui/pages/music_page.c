#include "page.h"

#include <stdint.h>
#include <string.h>

#include "bmp_image.h"
#include "navigation_bar.h"
#include "play_music.h"
#include "status_bar.h"
#include "user_memory.h"
#include "user_utils.h"

#define MUSIC_SPECTRUM_BAR_COUNT 40
#define MUSIC_LIST_TOP           435
#define MUSIC_LIST_ROW_HEIGHT    54
#define MUSIC_COVER_WIDTH        124
#define MUSIC_COVER_HEIGHT       124
#define MUSIC_COVER_DATA_BYTES   (MUSIC_COVER_WIDTH * MUSIC_COVER_HEIGHT * 3)

#ifdef SIMULATOR
#define MUSIC_COVER_PATH SIMULATOR_UDISK_DIR "/music_cover.bmp"
#else
#define MUSIC_COVER_PATH "1:/music_cover.bmp"
#endif

typedef struct {
    lv_obj_t *viewport;
    lv_obj_t *content;
    lv_obj_t *spectrum;
    lv_obj_t *titleLabel;
    lv_obj_t *infoLabel;
    lv_obj_t *playLabel;
    lv_obj_t *progressSlider;
    lv_obj_t *timeLabel;
    lv_timer_t *animationTimer;
    uint32_t trackCount;
    uint32_t currentTrack;
    uint16_t spectrumPhase;
    bool seeking;
} MusicPageValues_t;

static void MusicPageInit(void);
static void MusicPageDeinit(void);
static void MusicPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void CreatePlayer(MusicPageValues_t *values);
static void CreateTrackList(MusicPageValues_t *values);
static lv_obj_t *CreateControlButton(lv_obj_t *parent, const char *symbol,
                                     int32_t x);
static void UpdateTrackDisplay(MusicPageValues_t *values);
static void UpdatePlaybackDisplay(MusicPageValues_t *values);
static bool LoadAlbumImage(void);
static void PlayButtonHandler(lv_event_t *event);
static void PreviousButtonHandler(lv_event_t *event);
static void NextButtonHandler(lv_event_t *event);
static void TrackButtonHandler(lv_event_t *event);
static void AllTracksHandler(lv_event_t *event);
static void VolumeSliderHandler(lv_event_t *event);
static void ProgressSliderHandler(lv_event_t *event);
static void AnimationTimerHandler(lv_timer_t *timer);
static void SpectrumDrawHandler(lv_event_t *event);
static void UpdateTimeLabel(MusicPageValues_t *values);

Page_t g_musicPage = {
    .init = MusicPageInit,
    .deinit = MusicPageDeinit,
    .msgHandler = MusicPageMsgHandler,
    .fullScreen = false,
};

static lv_image_dsc_t g_albumImageDsc;
static uint8_t *g_albumImageData;

static void MusicPageInit(void)
{
    MusicPageValues_t *values;
    int32_t contentHeight;
    int32_t viewportHeight;

    values = SRAM_MALLOC(sizeof(MusicPageValues_t));
    memset(values, 0, sizeof(MusicPageValues_t));
    lv_obj_set_user_data(GetPageBackground(), values);

    CreateGeneralNavigationBar();
    values->trackCount = PlayMusicGetTrackCount();
    values->currentTrack = PlayMusicGetCurrentIndex();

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
    SRAM_FREE(values);
}

static void MusicPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(code);
    UNUSED(data);
    UNUSED(dataLen);
}

static void CreatePlayer(MusicPageValues_t *values)
{
    lv_obj_t *button;
    lv_obj_t *handle;
    lv_obj_t *handleLine;
    lv_obj_t *albumImage;
    lv_obj_t *volumeLabel;
    lv_obj_t *volumeSlider;
    bool albumImageReady;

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
    lv_obj_set_size(values->spectrum, 190, 190);
    lv_obj_align(values->spectrum, LV_ALIGN_TOP_MID, 0, 76);
    lv_obj_remove_flag(values->spectrum, LV_OBJ_FLAG_SCROLLABLE |
                       LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(values->spectrum, SpectrumDrawHandler,
                        LV_EVENT_DRAW_MAIN, values);

    albumImageReady = LoadAlbumImage();
    if (albumImageReady) {
        albumImage = lv_image_create(values->spectrum);
        lv_image_set_src(albumImage, &g_albumImageDsc);
        lv_obj_center(albumImage);
    }

    button = CreateControlButton(values->content, LV_SYMBOL_PREV, -72);
    lv_obj_add_event_cb(button, PreviousButtonHandler, LV_EVENT_CLICKED,
                        values);
    button = CreateControlButton(values->content, LV_SYMBOL_PLAY, 0);
    values->playLabel = lv_obj_get_child(button, 0);
    lv_obj_add_event_cb(button, PlayButtonHandler, LV_EVENT_CLICKED, values);
    button = CreateControlButton(values->content, LV_SYMBOL_NEXT, 72);
    lv_obj_add_event_cb(button, NextButtonHandler, LV_EVENT_CLICKED, values);

    values->progressSlider = lv_slider_create(values->content);
    lv_obj_set_size(values->progressSlider, 244, 5);
    lv_obj_align(values->progressSlider, LV_ALIGN_TOP_MID, 0, 337);
    lv_slider_set_range(values->progressSlider, 0, 1000);
    lv_obj_add_event_cb(values->progressSlider, ProgressSliderHandler,
                        LV_EVENT_ALL, values);
    lv_obj_set_style_bg_color(values->progressSlider, lv_color_hex(0x34304e),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_color(values->progressSlider, lv_color_hex(0x7b61ff),
                              LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(values->progressSlider, lv_color_white(),
                              LV_PART_KNOB);
    lv_obj_set_style_pad_all(values->progressSlider, 4, LV_PART_KNOB);

    values->timeLabel = lv_label_create(values->content);
    lv_obj_set_width(values->timeLabel, 244);
    lv_obj_set_style_text_align(values->timeLabel, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_color(values->timeLabel, lv_color_hex(0x8a86b8), 0);
    lv_obj_align(values->timeLabel, LV_ALIGN_TOP_MID, 0, 352);

    volumeLabel = lv_label_create(values->content);
    lv_label_set_text(volumeLabel, LV_SYMBOL_VOLUME_MID);
    lv_obj_set_style_text_color(volumeLabel, lv_color_hex(0x8a86b8), 0);
    lv_obj_align(volumeLabel, LV_ALIGN_TOP_LEFT, 27, 56);
    volumeLabel = lv_label_create(values->content);
    lv_label_set_text(volumeLabel, LV_SYMBOL_VOLUME_MAX);
    lv_obj_set_style_text_color(volumeLabel, lv_color_hex(0x8a86b8), 0);
    lv_obj_align(volumeLabel, LV_ALIGN_TOP_RIGHT, -27, 56);

    volumeSlider = lv_slider_create(values->content);
    lv_obj_set_size(volumeSlider, 220, 5);
    lv_obj_align(volumeSlider, LV_ALIGN_TOP_MID, 0, 62);
    lv_slider_set_range(volumeSlider, 0, 100);
    lv_slider_set_value(volumeSlider, PlayMusicGetVolume(), LV_ANIM_OFF);
    lv_obj_set_style_bg_color(volumeSlider, lv_color_hex(0x34304e),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_color(volumeSlider, lv_color_hex(0x7b61ff),
                              LV_PART_INDICATOR);
    lv_obj_add_event_cb(volumeSlider, VolumeSliderHandler,
                        LV_EVENT_VALUE_CHANGED, NULL);

    handle = lv_obj_create(values->content);
    lv_obj_remove_style_all(handle);
    lv_obj_set_size(handle, 160, 52);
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
    UpdatePlaybackDisplay(values);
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

    if (values->trackCount == 0) {
        lv_obj_t *emptyLabel;

        emptyLabel = lv_label_create(values->content);
        lv_label_set_text(emptyLabel, "No MP3 files on SD card");
        lv_obj_set_style_text_color(emptyLabel, lv_color_hex(0x8a86b8), 0);
        lv_obj_align(emptyLabel, LV_ALIGN_TOP_MID, 0, MUSIC_LIST_TOP + 40);
        return;
    }

    for (uint32_t index = 0; index < values->trackCount; index++) {
        PlayMusicTrack_t track;
        lv_obj_t *button;
        lv_obj_t *title;
        lv_obj_t *info;
        bool found;

        found = PlayMusicGetTrack(index, &track);
        if (!found) {
            continue;
        }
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
        lv_label_set_text(title, track.title);
        lv_obj_align(title, LV_ALIGN_TOP_LEFT, 4, 2);

        info = lv_label_create(button);
        lv_obj_set_width(info, 232);
        lv_label_set_long_mode(info, LV_LABEL_LONG_DOT);
        lv_label_set_text_fmt(info, "%s - %s", track.artist, track.album);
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
    PlayMusicTrack_t track;
    bool found;

    values->trackCount = PlayMusicGetTrackCount();
    values->currentTrack = PlayMusicGetCurrentIndex();
    found = PlayMusicGetCurrentTrack(&track);
    if (!found) {
        lv_label_set_text(values->titleLabel, "No MP3 files");
        lv_label_set_text(values->infoLabel, "Insert an SD card");
        lv_slider_set_value(values->progressSlider, 0, LV_ANIM_OFF);
        UpdateTimeLabel(values);
        return;
    }

    lv_label_set_text(values->titleLabel, track.title);
    lv_label_set_text_fmt(values->infoLabel, "%s  /  %s", track.artist,
                          track.album);
    UpdateTimeLabel(values);
}

static void UpdatePlaybackDisplay(MusicPageValues_t *values)
{
    PlayMusicState_t state;

    state = PlayMusicGetState();
    if (state == PLAY_MUSIC_PLAYING) {
        lv_label_set_text(values->playLabel, LV_SYMBOL_PAUSE);
    } else {
        lv_label_set_text(values->playLabel, LV_SYMBOL_PLAY);
    }
}

static bool LoadAlbumImage(void)
{
    bool loaded;

    if (g_albumImageData != NULL) {
        return true;
    }

    g_albumImageData = EXT_MALLOC(MUSIC_COVER_DATA_BYTES);
    loaded = BmpLoadCenteredRgb565A8(MUSIC_COVER_PATH, MUSIC_COVER_WIDTH,
                                     MUSIC_COVER_HEIGHT,
                                     g_albumImageData);
    if (!loaded) {
        EXT_FREE(g_albumImageData);
        g_albumImageData = NULL;
        return false;
    }

    memset(&g_albumImageDsc, 0, sizeof(g_albumImageDsc));
    g_albumImageDsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    g_albumImageDsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
    g_albumImageDsc.header.w = MUSIC_COVER_WIDTH;
    g_albumImageDsc.header.h = MUSIC_COVER_HEIGHT;
    g_albumImageDsc.header.stride = MUSIC_COVER_WIDTH * 2;
    g_albumImageDsc.data_size = MUSIC_COVER_DATA_BYTES;
    g_albumImageDsc.data = g_albumImageData;
    return true;
}

static void PlayButtonHandler(lv_event_t *event)
{
    MusicPageValues_t *values;
    PlayMusicState_t state;

    values = lv_event_get_user_data(event);
    state = PlayMusicGetState();
    if (state == PLAY_MUSIC_PLAYING) {
        PlayMusicPause();
    } else if (state == PLAY_MUSIC_PAUSED) {
        PlayMusicResume();
    } else {
        PlayMusicPlayCurrent();
    }
    UpdatePlaybackDisplay(values);
}

static void PreviousButtonHandler(lv_event_t *event)
{
    MusicPageValues_t *values;
    bool started;

    values = lv_event_get_user_data(event);
    started = PlayMusicPlayPrevious();
    if (started) {
        UpdateTrackDisplay(values);
        UpdatePlaybackDisplay(values);
    }
}

static void NextButtonHandler(lv_event_t *event)
{
    MusicPageValues_t *values;
    bool started;

    values = lv_event_get_user_data(event);
    started = PlayMusicPlayNext();
    if (started) {
        UpdateTrackDisplay(values);
        UpdatePlaybackDisplay(values);
    }
}

static void TrackButtonHandler(lv_event_t *event)
{
    MusicPageValues_t *values;
    uint32_t trackIndex;
    bool started;

    values = lv_obj_get_user_data(GetPageBackground());
    trackIndex = (uint32_t)(uintptr_t)lv_event_get_user_data(event);
    started = PlayMusicPlay(trackIndex);
    if (!started) {
        return;
    }
    UpdateTrackDisplay(values);
    UpdatePlaybackDisplay(values);
    lv_obj_scroll_to_y(values->viewport, 0, LV_ANIM_ON);
}

static void AllTracksHandler(lv_event_t *event)
{
    MusicPageValues_t *values;

    values = lv_event_get_user_data(event);
    lv_obj_scroll_to_y(values->viewport, MUSIC_LIST_TOP - 18, LV_ANIM_ON);
}

static void VolumeSliderHandler(lv_event_t *event)
{
    lv_obj_t *slider;
    int32_t volume;

    slider = lv_event_get_target(event);
    volume = lv_slider_get_value(slider);
    PlayMusicSetVolume((uint8_t)volume);
}

static void ProgressSliderHandler(lv_event_t *event)
{
    MusicPageValues_t *values;
    PlayMusicTrack_t track;
    lv_event_code_t code;
    int32_t progress;
    uint32_t elapsedSeconds;
    bool found;
    bool seekOk;

    values = lv_event_get_user_data(event);
    code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED) {
        values->seeking = true;
        return;
    }
    if ((code == LV_EVENT_VALUE_CHANGED) && values->seeking) {
        found = PlayMusicGetCurrentTrack(&track);
        if (!found || (track.durationSeconds == 0)) {
            return;
        }
        progress = lv_slider_get_value(values->progressSlider);
        elapsedSeconds = (uint32_t)(((uint64_t)progress *
                                     track.durationSeconds) / 1000);
        lv_label_set_text_fmt(values->timeLabel,
                              "%lu:%02lu / %lu:%02lu",
                              (unsigned long)(elapsedSeconds / 60),
                              (unsigned long)(elapsedSeconds % 60),
                              (unsigned long)(track.durationSeconds / 60),
                              (unsigned long)(track.durationSeconds % 60));
        return;
    }
    if (code != LV_EVENT_RELEASED) {
        if (code == LV_EVENT_PRESS_LOST) {
            values->seeking = false;
            UpdateTimeLabel(values);
        }
        return;
    }

    values->seeking = false;
    found = PlayMusicGetCurrentTrack(&track);
    if (!found || (track.durationSeconds == 0)) {
        UpdateTimeLabel(values);
        return;
    }
    progress = lv_slider_get_value(values->progressSlider);
    elapsedSeconds = (uint32_t)(((uint64_t)progress *
                                 track.durationSeconds) / 1000);
    seekOk = PlayMusicSeek(elapsedSeconds);
    if (!seekOk) {
        UpdateTimeLabel(values);
    }
}

static void AnimationTimerHandler(lv_timer_t *timer)
{
    MusicPageValues_t *values;
    PlayMusicState_t state;
    uint32_t currentTrack;

    values = lv_timer_get_user_data(timer);
    state = PlayMusicGetState();
    currentTrack = PlayMusicGetCurrentIndex();
    if (currentTrack != values->currentTrack) {
        UpdateTrackDisplay(values);
    }
    UpdatePlaybackDisplay(values);
    if (!values->seeking) {
        UpdateTimeLabel(values);
    }

    if (state == PLAY_MUSIC_PLAYING) {
        values->spectrumPhase = (values->spectrumPhase + 9) % 360;
        lv_obj_invalidate(values->spectrum);
    }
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
        innerRadius = 76;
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
    PlayMusicTrack_t track;
    uint32_t elapsedSeconds;
    int32_t progress;
    bool found;

    elapsedSeconds = PlayMusicGetElapsedSeconds();
    found = PlayMusicGetCurrentTrack(&track);
    if (found && (track.durationSeconds > 0)) {
        progress = (int32_t)(elapsedSeconds * 1000 / track.durationSeconds);
        if (progress > 1000) {
            progress = 1000;
        }
        lv_slider_set_value(values->progressSlider, progress, LV_ANIM_OFF);
        lv_label_set_text_fmt(values->timeLabel,
                              "%lu:%02lu / %lu:%02lu",
                              (unsigned long)(elapsedSeconds / 60),
                              (unsigned long)(elapsedSeconds % 60),
                              (unsigned long)(track.durationSeconds / 60),
                              (unsigned long)(track.durationSeconds % 60));
    } else {
        lv_slider_set_value(values->progressSlider, 0, LV_ANIM_OFF);
        lv_label_set_text_fmt(values->timeLabel, "%lu:%02lu / --:--",
                              (unsigned long)(elapsedSeconds / 60),
                              (unsigned long)(elapsedSeconds % 60));
    }
}
