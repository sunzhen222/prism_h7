#include "page.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "images_declare.h"
#include "navigation_bar.h"
#include "record_audio.h"
#include "status_bar.h"
#include "user_memory.h"
#include "user_utils.h"
#ifndef SIMULATOR
#include "audio_task.h"
#include "ff.h"
#include "usb_task.h"
#include "user_fs.h"
#endif

#define PLAYBACK_MAX_FILE_COUNT        10
#define PLAYBACK_FILE_NAME_LENGTH      64
#define PLAYBACK_FILE_PATH_LENGTH      96
#define PLAYBACK_WAV_HEADER_SIZE       44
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
    char name[PLAYBACK_FILE_NAME_LENGTH];
    uint32_t fileSize;
    uint32_t sampleRate;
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
    lv_obj_t *fileButtons[PLAYBACK_MAX_FILE_COUNT];
    lv_obj_t *fileIcons[PLAYBACK_MAX_FILE_COUNT];
    lv_timer_t *uiTimer;
    PlaybackFile_t files[PLAYBACK_MAX_FILE_COUNT];
    PlaybackState_t state;
    uint32_t fileCount;
    uint32_t totalFileCount;
    uint32_t selectedIndex;
    uint32_t elapsedDeciseconds;
    uint16_t waveformPhase;
    bool localStorageActive;
    bool fileListReady;
    bool seeking;
} PlaybackPageValues_t;

static void PlaybackPageInit(void);
static void PlaybackPageDeinit(void);
static void PlaybackPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static bool LoadPlaybackFiles(PlaybackPageValues_t *values);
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
#ifndef SIMULATOR
static bool ReadPlaybackFile(const char *name, PlaybackFile_t *file);
static bool PlaybackNameIsWav(const char *name);
static void InsertPlaybackFile(PlaybackPageValues_t *values, const PlaybackFile_t *file);
static uint16_t ReadLe16(const uint8_t *data);
static uint32_t ReadLe32(const uint8_t *data);
static bool StartPlayback(PlaybackPageValues_t *values);
#endif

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
    bool filesReady = false;
    bool storageReady = true;

    values = SRAM_MALLOC(sizeof(PlaybackPageValues_t));
    memset(values, 0, sizeof(PlaybackPageValues_t));
#ifndef SIMULATOR
    storageReady = UsbMscSuspendForLocalStorage();
#endif
    values->localStorageActive = storageReady;
    if (storageReady) {
        filesReady = LoadPlaybackFiles(values);
    }
    values->fileListReady = filesReady;
    background = GetPageBackground();
    lv_obj_set_user_data(background, values);
    lv_obj_set_style_bg_color(background, lv_color_black(), 0);
    lv_obj_set_style_border_width(background, 0, 0);
    lv_obj_set_style_pad_all(background, 0, 0);

    CreatePlaybackNavigationBar();
    CreatePlaybackPlayer(values);
    CreatePlaybackFileList(values);
    if (values->fileCount > 0) {
        SelectPlaybackFile(values, 0);
    } else {
        UpdatePlaybackDisplay(values);
    }
    values->uiTimer = lv_timer_create(PlaybackTimerHandler, PLAYBACK_TIMER_PERIOD_MS, values);
}

static void PlaybackPageDeinit(void)
{
    PlaybackPageValues_t *values;
#ifndef SIMULATOR
    bool resumeReady;
#endif

    values = lv_obj_get_user_data(GetPageBackground());
    if (values->uiTimer != NULL) {
        lv_timer_delete(values->uiTimer);
    }
#ifndef SIMULATOR
    if (values->localStorageActive) {
        AudioTaskStopAndWait(UINT32_MAX);
        resumeReady = UsbMscResumeFromLocalStorage();
        if (!resumeReady) {
            printf("recordings usb storage resume failed\n");
        }
    }
#endif
    SRAM_FREE(values);
}

static void PlaybackPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(code);
    UNUSED(data);
    UNUSED(dataLen);
}

static bool LoadPlaybackFiles(PlaybackPageValues_t *values)
{
#ifdef SIMULATOR
    values->fileCount = 0;
    values->totalFileCount = 0;
    return true;
#else
    DIR directory;
    FILINFO fileInfo;
    PlaybackFile_t file;
    FRESULT result;
    bool accessReady;
    bool wavName;
    bool fileReady;

    values->fileCount = 0;
    values->totalFileCount = 0;
    accessReady = FsMcuAccessBegin();
    if (!accessReady) {
        return false;
    }
    result = f_opendir(&directory, RECORD_AUDIO_DIRECTORY_PATH);
    if ((result == FR_NO_PATH) || (result == FR_NO_FILE)) {
        FsMcuAccessEnd();
        return true;
    }
    if (result != FR_OK) {
        FsMcuAccessEnd();
        return false;
    }

    for (;;) {
        result = f_readdir(&directory, &fileInfo);
        if ((result != FR_OK) || (fileInfo.fname[0] == '\0')) {
            break;
        }
        if ((fileInfo.fattrib & AM_DIR) != 0) {
            continue;
        }
        wavName = PlaybackNameIsWav(fileInfo.fname);
        if (!wavName) {
            continue;
        }
        fileReady = ReadPlaybackFile(fileInfo.fname, &file);
        if (fileReady) {
            values->totalFileCount++;
            InsertPlaybackFile(values, &file);
        }
    }
    f_closedir(&directory);
    FsMcuAccessEnd();
    return result == FR_OK;
#endif
}

#ifndef SIMULATOR
static bool ReadPlaybackFile(const char *name, PlaybackFile_t *file)
{
    FIL handle;
    FRESULT result;
    UINT readBytes;
    FSIZE_t fileSize;
    uint8_t header[PLAYBACK_WAV_HEADER_SIZE];
    uint32_t sampleRate;
    uint32_t byteRate;
    uint32_t dataSize;
    uint16_t audioFormat;
    uint16_t channelCount;
    uint16_t bitsPerSample;
    char path[PLAYBACK_FILE_PATH_LENGTH];
    size_t nameLength;
    int riffCompare;
    int waveCompare;
    int formatCompare;
    int dataCompare;
    bool headerReady;

    nameLength = strlen(name);
    if (nameLength >= sizeof(file->name)) {
        return false;
    }
    snprintf(path, sizeof(path), RECORD_AUDIO_DIRECTORY_PATH "/%s", name);
    result = f_open(&handle, path, FA_READ);
    if (result != FR_OK) {
        return false;
    }
    fileSize = f_size(&handle);
    result = f_read(&handle, header, sizeof(header), &readBytes);
    f_close(&handle);
    if ((result != FR_OK) || (readBytes != sizeof(header)) || (fileSize < sizeof(header))) {
        return false;
    }

    riffCompare = memcmp(&header[0], "RIFF", 4);
    waveCompare = memcmp(&header[8], "WAVE", 4);
    formatCompare = memcmp(&header[12], "fmt ", 4);
    dataCompare = memcmp(&header[36], "data", 4);
    audioFormat = ReadLe16(&header[20]);
    channelCount = ReadLe16(&header[22]);
    sampleRate = ReadLe32(&header[24]);
    byteRate = ReadLe32(&header[28]);
    bitsPerSample = ReadLe16(&header[34]);
    dataSize = ReadLe32(&header[40]);
    headerReady = (riffCompare == 0) && (waveCompare == 0) && (formatCompare == 0) && (dataCompare == 0) &&
                  (audioFormat == 1) && (channelCount > 0) && (sampleRate > 0) && (byteRate > 0) &&
                  (bitsPerSample > 0) && (dataSize <= fileSize - sizeof(header));
    if (!headerReady) {
        return false;
    }

    memset(file, 0, sizeof(*file));
    memcpy(file->name, name, nameLength + 1);
    file->fileSize = (uint32_t)fileSize;
    file->sampleRate = sampleRate;
    file->durationDeciseconds = (uint32_t)(((uint64_t)dataSize * 10 + byteRate - 1) / byteRate);
    if (file->durationDeciseconds == 0) {
        file->durationDeciseconds = 1;
    }
    return true;
}

static bool PlaybackNameIsWav(const char *name)
{
    size_t nameLength;
    const char *suffix;
    bool wavSuffix;

    nameLength = strlen(name);
    if (nameLength < 4) {
        return false;
    }
    suffix = &name[nameLength - 4];
    wavSuffix = (suffix[0] == '.') && ((suffix[1] == 'w') || (suffix[1] == 'W')) &&
                ((suffix[2] == 'a') || (suffix[2] == 'A')) && ((suffix[3] == 'v') || (suffix[3] == 'V'));
    return wavSuffix;
}

static void InsertPlaybackFile(PlaybackPageValues_t *values, const PlaybackFile_t *file)
{
    uint32_t insertIndex;
    uint32_t moveIndex;
    uint32_t newCount;
    int nameCompare;

    insertIndex = 0;
    while (insertIndex < values->fileCount) {
        nameCompare = strcmp(file->name, values->files[insertIndex].name);
        if (nameCompare > 0) {
            break;
        }
        insertIndex++;
    }
    if (insertIndex >= PLAYBACK_MAX_FILE_COUNT) {
        return;
    }
    newCount = values->fileCount;
    if (newCount < PLAYBACK_MAX_FILE_COUNT) {
        newCount++;
    }
    moveIndex = newCount;
    while (moveIndex > insertIndex + 1) {
        values->files[moveIndex - 1] = values->files[moveIndex - 2];
        moveIndex--;
    }
    values->files[insertIndex] = *file;
    values->fileCount = newCount;
}

static uint16_t ReadLe16(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint32_t ReadLe32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}
#endif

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
    lv_label_set_text_fmt(countLabel, "%u FILES", (unsigned int)values->totalFileCount);
    lv_obj_set_style_text_color(countLabel, lv_color_hex(PLAYBACK_MUTED_TEXT_COLOR), 0);
    lv_obj_align(countLabel, LV_ALIGN_TOP_RIGHT, -18, 226);

    list = lv_obj_create(values->content);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, 288, 137);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 247);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);

    if (values->fileCount == 0) {
        lv_obj_t *emptyLabel;
        const char *emptyText;

        if (!values->localStorageActive) {
            emptyText = "storage unavailable";
        } else if (!values->fileListReady) {
            emptyText = "recordings load failed";
        } else {
            emptyText = "no recordings";
        }
        emptyLabel = lv_label_create(list);
        lv_label_set_text(emptyLabel, emptyText);
        lv_obj_set_style_text_color(emptyLabel, lv_color_hex(PLAYBACK_MUTED_TEXT_COLOR), 0);
        lv_obj_center(emptyLabel);
        return;
    }

    for (uint32_t index = 0; index < values->fileCount; index++) {
        lv_obj_t *title;
        lv_obj_t *detail;
        lv_obj_t *duration;
        uint32_t sizeTenths;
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
        lv_label_set_text(title, values->files[index].name);
        lv_obj_set_style_text_color(title, lv_color_hex(PLAYBACK_TEXT_COLOR), 0);
        lv_obj_align(title, LV_ALIGN_TOP_LEFT, 39, 2);

        sizeTenths = (uint32_t)(((uint64_t)values->files[index].fileSize * 10 + 512) / 1024);
        detail = lv_label_create(values->fileButtons[index]);
        lv_label_set_text_fmt(detail, "%lu.%lu KB", (unsigned long)(sizeTenths / 10), (unsigned long)(sizeTenths % 10));
        lv_obj_set_style_text_color(detail, lv_color_hex(PLAYBACK_MUTED_TEXT_COLOR), 0);
        lv_obj_align(detail, LV_ALIGN_BOTTOM_LEFT, 39, -2);

        totalSeconds = values->files[index].durationDeciseconds / 10;
        duration = lv_label_create(values->fileButtons[index]);
        lv_label_set_text_fmt(duration, "%lu:%02lu", (unsigned long)(totalSeconds / 60), (unsigned long)(totalSeconds % 60));
        lv_obj_set_style_text_color(duration, lv_color_hex(PLAYBACK_MUTED_TEXT_COLOR), 0);
        lv_obj_align(duration, LV_ALIGN_RIGHT_MID, -4, 0);
    }
}

static void SelectPlaybackFile(PlaybackPageValues_t *values, uint32_t fileIndex)
{
    if (fileIndex >= values->fileCount) {
        return;
    }
#ifndef SIMULATOR
    AudioTaskStop();
#endif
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

    if (values->fileCount == 0) {
        lv_label_set_text(values->titleLabel, "No recordings");
        lv_label_set_text(values->metaLabel, "record a new file to get started");
        lv_label_set_text(values->playIcon, LV_SYMBOL_PLAY);
        lv_label_set_text(values->timeLabel, "0:00  /  0:00");
        lv_slider_set_value(values->progressSlider, 0, LV_ANIM_OFF);
        lv_obj_add_state(values->playButton, LV_STATE_DISABLED);
        lv_obj_invalidate(values->waveform);
        return;
    }
    lv_obj_remove_state(values->playButton, LV_STATE_DISABLED);

    file = &values->files[values->selectedIndex];
    totalSeconds = file->durationDeciseconds / 10;
    lv_label_set_text(values->titleLabel, file->name);
    lv_label_set_text_fmt(values->metaLabel, "WAV   " LV_SYMBOL_BULLET "   %lu KHZ   " LV_SYMBOL_BULLET "   %lu:%02lu", (unsigned long)(file->sampleRate / 1000), (unsigned long)(totalSeconds / 60), (unsigned long)(totalSeconds % 60));
    if (values->state == PLAYBACK_STATE_PLAYING) {
        lv_label_set_text(values->playIcon, LV_SYMBOL_PAUSE);
    } else {
        lv_label_set_text(values->playIcon, LV_SYMBOL_PLAY);
    }

    for (uint32_t index = 0; index < values->fileCount; index++) {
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

    if (values->fileCount == 0) {
        return;
    }
    file = &values->files[values->selectedIndex];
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
    for (uint32_t index = 0; index < values->fileCount; index++) {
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
#ifndef SIMULATOR
    bool playbackQueued;
#endif

    values = lv_event_get_user_data(event);
    if (values->fileCount == 0) {
        return;
    }
    file = &values->files[values->selectedIndex];
    if (values->state == PLAYBACK_STATE_PLAYING) {
#ifndef SIMULATOR
        AudioTaskPause();
#endif
        values->state = PLAYBACK_STATE_PAUSED;
    } else {
        if (values->elapsedDeciseconds >= file->durationDeciseconds) {
            values->elapsedDeciseconds = 0;
        }
#ifndef SIMULATOR
        if (values->state == PLAYBACK_STATE_PAUSED) {
            AudioTaskResume();
            playbackQueued = true;
        } else {
            playbackQueued = StartPlayback(values);
        }
        if (!playbackQueued) {
            return;
        }
#endif
        values->state = PLAYBACK_STATE_PLAYING;
    }
    UpdatePlaybackDisplay(values);
}

static void PlaybackPreviousButtonEventHandler(lv_event_t *event)
{
    PlaybackPageValues_t *values;
    uint32_t fileIndex;

    values = lv_event_get_user_data(event);
    if (values->fileCount == 0) {
        return;
    }
    fileIndex = values->selectedIndex;
    if (fileIndex == 0) {
        fileIndex = values->fileCount - 1;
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
    if (values->fileCount == 0) {
        return;
    }
    fileIndex = (values->selectedIndex + 1) % values->fileCount;
    SelectPlaybackFile(values, fileIndex);
}

static void PlaybackSliderEventHandler(lv_event_t *event)
{
    PlaybackPageValues_t *values;
    const PlaybackFile_t *file;
    lv_event_code_t eventCode;
    int32_t progress;

    values = lv_event_get_user_data(event);
    if (values->fileCount == 0) {
        return;
    }
    eventCode = lv_event_get_code(event);
    if (eventCode == LV_EVENT_PRESSED) {
        values->seeking = true;
        return;
    }
    if ((eventCode == LV_EVENT_VALUE_CHANGED) && values->seeking) {
        file = &values->files[values->selectedIndex];
        progress = lv_slider_get_value(values->progressSlider);
        values->elapsedDeciseconds = (uint32_t)((uint64_t)progress * file->durationDeciseconds / 1000);
        UpdatePlaybackTime(values);
        lv_obj_invalidate(values->waveform);
        return;
    }
    if (eventCode == LV_EVENT_RELEASED) {
        values->seeking = false;
#ifndef SIMULATOR
        if (values->state == PLAYBACK_STATE_PLAYING) {
            bool playbackQueued;

            playbackQueued = StartPlayback(values);
            if (!playbackQueued) {
                values->state = PLAYBACK_STATE_STOPPED;
                UpdatePlaybackDisplay(values);
            }
        } else if (values->state == PLAYBACK_STATE_PAUSED) {
            AudioTaskStop();
            values->state = PLAYBACK_STATE_STOPPED;
            UpdatePlaybackDisplay(values);
        }
#endif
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
    if (values->fileCount == 0) {
        return;
    }
    playbackEnded = false;
    if ((values->state == PLAYBACK_STATE_PLAYING) && !values->seeking) {
        file = &values->files[values->selectedIndex];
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

#ifndef SIMULATOR
static bool StartPlayback(PlaybackPageValues_t *values)
{
    char path[PLAYBACK_FILE_PATH_LENGTH];
    const PlaybackFile_t *file;
    int pathLength;
    bool playbackQueued;

    file = &values->files[values->selectedIndex];
    pathLength = snprintf(path, sizeof(path), RECORD_AUDIO_DIRECTORY_PATH "/%s", file->name);
    if ((pathLength < 0) || ((size_t)pathLength >= sizeof(path))) {
        return false;
    }
    playbackQueued = AudioTaskPlayWavMaxVolume(path, values->elapsedDeciseconds);
    return playbackQueued;
}
#endif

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
    if (values->fileCount == 0) {
        return;
    }
    file = &values->files[values->selectedIndex];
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
