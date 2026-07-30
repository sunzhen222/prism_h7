#include "page.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gallery.h"
#include "images_declare.h"
#include "navigation_bar.h"
#include "status_bar.h"
#include "ui_font.h"
#include "user_memory.h"
#include "user_utils.h"
#ifndef SIMULATOR
#include "usb_task.h"
#endif

#define GALLERY_COLUMN_COUNT          3
#define GALLERY_SLOT_ROW_COUNT        4
#define GALLERY_SLOT_COUNT            (GALLERY_COLUMN_COUNT * GALLERY_SLOT_ROW_COUNT)
#define GALLERY_COLUMN_STEP           104
#define GALLERY_ROW_STEP              152
#define GALLERY_GRID_LEFT             8
#define GALLERY_GRID_TOP              4
#define GALLERY_LVGL_PATH_SIZE        (GALLERY_PHOTO_PATH_SIZE + 2)
#define GALLERY_LVGL_DRIVE_PREFIX     "A:"
#define GALLERY_THUMBNAIL_BYTES       (GALLERY_THUMBNAIL_WIDTH * GALLERY_THUMBNAIL_HEIGHT * sizeof(uint16_t))
#define GALLERY_SELECTION_SIZE        20
#define GALLERY_SELECTION_MARGIN      4
#define GALLERY_SELECTION_COLOR       0x2196f3

typedef struct {
    lv_obj_t *viewport;
    lv_obj_t *content;
    lv_obj_t *slots[GALLERY_SLOT_COUNT];
    lv_obj_t *selectionIndicators[GALLERY_SLOT_COUNT];
    lv_obj_t *deleteButton;
    lv_obj_t *fullScreen;
    lv_image_dsc_t thumbnailDescriptors[GALLERY_SLOT_COUNT];
    uint8_t *selectedPhotos;
    uint32_t photoCount;
    uint32_t selectedCount;
    uint32_t firstRow;
    bool localStorageActive;
    bool selectionMode;
    bool longPressHandled;
} GalleryPageValues_t;

static void GalleryPageInit(void);
static void GalleryPageDeinit(void);
static void GalleryPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static bool GalleryLoadPaths(GalleryPageValues_t *values);
static void GalleryCreateNavigationBar(GalleryPageValues_t *values);
static void GalleryCreateGrid(GalleryPageValues_t *values);
static void GalleryCreateEmptyLabel(const char *text);
static void GalleryUpdateSlots(GalleryPageValues_t *values);
static void GalleryUpdateSelectionIndicators(GalleryPageValues_t *values);
static void GallerySetSelectionMode(GalleryPageValues_t *values, bool enabled);
static void GalleryTogglePhotoSelection(GalleryPageValues_t *values, uint32_t photoIndex);
static void GalleryScrollEventHandler(lv_event_t *event);
static void GalleryThumbnailEventHandler(lv_event_t *event);
static void GalleryBackButtonEventHandler(lv_event_t *event);
static void GalleryDeleteButtonEventHandler(lv_event_t *event);
static void GalleryFullScreenEventHandler(lv_event_t *event);
static void GalleryOpenFullScreen(GalleryPageValues_t *values, uint32_t photoIndex);
static void GalleryCloseFullScreen(GalleryPageValues_t *values);
static const char *GalleryGetPath(const GalleryPageValues_t *values, uint32_t photoIndex);
static void GalleryBuildLvglPath(char *destination, size_t destinationSize, const char *path);

Page_t g_galleryPage = {
    .init = GalleryPageInit,
    .deinit = GalleryPageDeinit,
    .msgHandler = GalleryPageMsgHandler,
    .fullScreen = false,
};

static void GalleryPageInit(void)
{
    GalleryPageValues_t *values;
    bool pathsReady;
    bool storageReady = true;
#ifndef SIMULATOR
    bool galleryReady;
#endif

    values = SRAM_MALLOC(sizeof(GalleryPageValues_t));
    memset(values, 0, sizeof(GalleryPageValues_t));
    values->firstRow = UINT32_MAX;
#ifndef SIMULATOR
    storageReady = UsbMscSuspendForLocalStorage();
#endif
    values->localStorageActive = storageReady;
    lv_obj_set_user_data(GetPageBackground(), values);

    GalleryCreateNavigationBar(values);
    if (!storageReady) {
        GalleryCreateEmptyLabel("storage unavailable");
        return;
    }
#ifndef SIMULATOR
    galleryReady = GalleryInit();
    if (!galleryReady) {
        GalleryCreateEmptyLabel("gallery load failed");
        return;
    }
#endif
    pathsReady = GalleryLoadPaths(values);
    if (!pathsReady) {
        GalleryCreateEmptyLabel("gallery load failed");
        return;
    }
    if (values->photoCount == 0) {
        GalleryCreateEmptyLabel("no photos");
        return;
    }
    values->selectedPhotos = EXT_MALLOC(values->photoCount);
    memset(values->selectedPhotos, 0, values->photoCount);
    GalleryCreateGrid(values);
}

static void GalleryPageDeinit(void)
{
    GalleryPageValues_t *values;
#ifndef SIMULATOR
    bool resumeReady;
#endif

    values = lv_obj_get_user_data(GetPageBackground());
    if (values == NULL) {
        return;
    }
    GalleryCloseFullScreen(values);
#ifndef SIMULATOR
    if (values->localStorageActive) {
        resumeReady = UsbMscResumeFromLocalStorage();
        if (!resumeReady) {
            printf("gallery usb storage resume failed\n");
        }
    }
#endif
    EXT_FREE(values->selectedPhotos);
    SRAM_FREE(values);
}

static void GalleryPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(code);
    UNUSED(data);
    UNUSED(dataLen);
}

static bool GalleryLoadPaths(GalleryPageValues_t *values)
{
#ifdef SIMULATOR
    values->photoCount = 0;
    return true;
#else
    bool cacheReady;

    cacheReady = GalleryThumbnailCacheReady();
    values->photoCount = GalleryGetCachedPhotoCount();
    return cacheReady;
#endif
}

static void GalleryCreateNavigationBar(GalleryPageValues_t *values)
{
    NavigationBar_t navigationBar = {
        .leftImgSrc = &img_back,
        .leftBtnCb = GalleryBackButtonEventHandler,
        .rightImgSrc = LV_SYMBOL_TRASH,
        .rightBtnCb = GalleryDeleteButtonEventHandler,
        .middleText = "Gallery",
        .rightButton = &values->deleteButton,
    };

    CreateNavigationBar(&navigationBar);
    lv_obj_add_flag(values->deleteButton, LV_OBJ_FLAG_HIDDEN);
}

static void GalleryCreateGrid(GalleryPageValues_t *values)
{
    int32_t viewportHeight;
    int32_t contentHeight;
    uint32_t rowCount;

    viewportHeight = lv_display_get_vertical_resolution(NULL) - STATUS_BAR_HEIGHT - NAVIGATION_BAR_HEIGHT;
    rowCount = (values->photoCount + GALLERY_COLUMN_COUNT - 1) / GALLERY_COLUMN_COUNT;
    contentHeight = GALLERY_GRID_TOP + (int32_t)rowCount * GALLERY_ROW_STEP;
    if (contentHeight < viewportHeight) {
        contentHeight = viewportHeight;
    }

    values->viewport = lv_obj_create(GetPageBackground());
    lv_obj_remove_style_all(values->viewport);
    lv_obj_set_size(values->viewport, lv_pct(100), viewportHeight);
    lv_obj_align(values->viewport, LV_ALIGN_TOP_LEFT, 0, NAVIGATION_BAR_HEIGHT);
    lv_obj_set_scroll_dir(values->viewport, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(values->viewport, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_add_event_cb(values->viewport, GalleryScrollEventHandler, LV_EVENT_SCROLL, values);

    values->content = lv_obj_create(values->viewport);
    lv_obj_remove_style_all(values->content);
    lv_obj_set_size(values->content, lv_pct(100), contentHeight);
    lv_obj_align(values->content, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_remove_flag(values->content, LV_OBJ_FLAG_SCROLLABLE);

    for (uint32_t slotIndex = 0; slotIndex < GALLERY_SLOT_COUNT; slotIndex++) {
        lv_obj_t *checkLabel;

        memset(&values->thumbnailDescriptors[slotIndex], 0, sizeof(lv_image_dsc_t));
        values->slots[slotIndex] = lv_image_create(values->content);
        lv_obj_set_size(values->slots[slotIndex], GALLERY_THUMBNAIL_WIDTH, GALLERY_THUMBNAIL_HEIGHT);
        lv_obj_set_style_bg_color(values->slots[slotIndex], lv_color_hex(0x181818), 0);
        lv_obj_set_style_bg_opa(values->slots[slotIndex], LV_OPA_COVER, 0);
        lv_obj_set_style_radius(values->slots[slotIndex], 0, 0);
        lv_obj_add_flag(values->slots[slotIndex], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_opa(values->slots[slotIndex], LV_OPA_60, LV_STATE_PRESSED);
        lv_obj_add_event_cb(values->slots[slotIndex], GalleryThumbnailEventHandler, LV_EVENT_PRESSED, values);
        lv_obj_add_event_cb(values->slots[slotIndex], GalleryThumbnailEventHandler, LV_EVENT_LONG_PRESSED, values);
        lv_obj_add_event_cb(values->slots[slotIndex], GalleryThumbnailEventHandler, LV_EVENT_CLICKED, values);

        values->selectionIndicators[slotIndex] = lv_obj_create(values->slots[slotIndex]);
        lv_obj_remove_style_all(values->selectionIndicators[slotIndex]);
        lv_obj_set_size(values->selectionIndicators[slotIndex], GALLERY_SELECTION_SIZE, GALLERY_SELECTION_SIZE);
        lv_obj_align(values->selectionIndicators[slotIndex], LV_ALIGN_BOTTOM_RIGHT, -GALLERY_SELECTION_MARGIN, -GALLERY_SELECTION_MARGIN);
        lv_obj_set_style_radius(values->selectionIndicators[slotIndex], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(values->selectionIndicators[slotIndex], lv_color_hex(GALLERY_SELECTION_COLOR), 0);
        lv_obj_set_style_bg_opa(values->selectionIndicators[slotIndex], LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(values->selectionIndicators[slotIndex], lv_color_white(), 0);
        lv_obj_set_style_border_width(values->selectionIndicators[slotIndex], 2, 0);
        lv_obj_remove_flag(values->selectionIndicators[slotIndex], LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(values->selectionIndicators[slotIndex], LV_OBJ_FLAG_HIDDEN);

        checkLabel = lv_label_create(values->selectionIndicators[slotIndex]);
        lv_label_set_text(checkLabel, LV_SYMBOL_OK);
        lv_obj_set_style_text_color(checkLabel, lv_color_white(), 0);
        lv_obj_center(checkLabel);
        lv_obj_remove_flag(checkLabel, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    }
    GalleryUpdateSlots(values);
}

static void GalleryCreateEmptyLabel(const char *text)
{
    lv_obj_t *label;

    label = lv_label_create(GetPageBackground());
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, UiFontGetDefault(), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(0x8a8a8a), 0);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, NAVIGATION_BAR_HEIGHT / 2);
}

static void GalleryUpdateSlots(GalleryPageValues_t *values)
{
    int32_t scrollY;
    uint32_t firstRow;

    scrollY = lv_obj_get_scroll_y(values->viewport);
    if (scrollY < 0) {
        scrollY = 0;
    }
    firstRow = (uint32_t)scrollY / GALLERY_ROW_STEP;
    if (firstRow > 0) {
        firstRow--;
    }
    if (firstRow == values->firstRow) {
        return;
    }
    values->firstRow = firstRow;

    for (uint32_t slotIndex = 0; slotIndex < GALLERY_SLOT_COUNT; slotIndex++) {
        uint32_t rowOffset = slotIndex / GALLERY_COLUMN_COUNT;
        uint32_t column = slotIndex % GALLERY_COLUMN_COUNT;
        uint32_t row = firstRow + rowOffset;
        uint32_t photoIndex = row * GALLERY_COLUMN_COUNT + column;
        const uint16_t *thumbnailPixels;
        lv_image_dsc_t *thumbnailDescriptor;

        if (photoIndex >= values->photoCount) {
            lv_image_set_src(values->slots[slotIndex], NULL);
            lv_obj_add_flag(values->slots[slotIndex], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(values->selectionIndicators[slotIndex], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_user_data(values->slots[slotIndex], NULL);
            continue;
        }

#ifdef SIMULATOR
        thumbnailPixels = NULL;
#else
        thumbnailPixels = GalleryGetCachedThumbnail(photoIndex);
#endif
        if (thumbnailPixels == NULL) {
            lv_image_set_src(values->slots[slotIndex], NULL);
            lv_obj_add_flag(values->slots[slotIndex], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(values->selectionIndicators[slotIndex], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_user_data(values->slots[slotIndex], NULL);
            continue;
        }
        thumbnailDescriptor = &values->thumbnailDescriptors[slotIndex];
        thumbnailDescriptor->header.magic = LV_IMAGE_HEADER_MAGIC;
        thumbnailDescriptor->header.cf = LV_COLOR_FORMAT_RGB565;
        thumbnailDescriptor->header.flags = 0;
        thumbnailDescriptor->header.w = GALLERY_THUMBNAIL_WIDTH;
        thumbnailDescriptor->header.h = GALLERY_THUMBNAIL_HEIGHT;
        thumbnailDescriptor->header.stride = GALLERY_THUMBNAIL_WIDTH * sizeof(uint16_t);
        thumbnailDescriptor->data_size = GALLERY_THUMBNAIL_BYTES;
        thumbnailDescriptor->data = (const uint8_t *)thumbnailPixels;
        lv_image_set_src(values->slots[slotIndex], NULL);
        lv_image_set_src(values->slots[slotIndex], thumbnailDescriptor);
        lv_obj_set_size(values->slots[slotIndex], GALLERY_THUMBNAIL_WIDTH, GALLERY_THUMBNAIL_HEIGHT);
        lv_obj_set_pos(values->slots[slotIndex], GALLERY_GRID_LEFT + (int32_t)column * GALLERY_COLUMN_STEP, GALLERY_GRID_TOP + (int32_t)row * GALLERY_ROW_STEP);
        lv_obj_set_user_data(values->slots[slotIndex], (void *)(uintptr_t)(photoIndex + 1));
        lv_obj_remove_flag(values->slots[slotIndex], LV_OBJ_FLAG_HIDDEN);
        if (values->selectionMode && (values->selectedPhotos[photoIndex] != 0)) {
            lv_obj_remove_flag(values->selectionIndicators[slotIndex], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(values->selectionIndicators[slotIndex], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void GalleryUpdateSelectionIndicators(GalleryPageValues_t *values)
{
    for (uint32_t slotIndex = 0; slotIndex < GALLERY_SLOT_COUNT; slotIndex++) {
        uintptr_t encodedIndex;
        uint32_t photoIndex;

        encodedIndex = (uintptr_t)lv_obj_get_user_data(values->slots[slotIndex]);
        if (encodedIndex == 0) {
            lv_obj_add_flag(values->selectionIndicators[slotIndex], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        photoIndex = (uint32_t)(encodedIndex - 1);
        if (values->selectionMode && (values->selectedPhotos[photoIndex] != 0)) {
            lv_obj_remove_flag(values->selectionIndicators[slotIndex], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(values->selectionIndicators[slotIndex], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void GallerySetSelectionMode(GalleryPageValues_t *values, bool enabled)
{
    values->selectionMode = enabled;
    if (enabled) {
        lv_obj_remove_flag(values->deleteButton, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(values->deleteButton, LV_OBJ_FLAG_HIDDEN);
    }
}

static void GalleryTogglePhotoSelection(GalleryPageValues_t *values, uint32_t photoIndex)
{
    if (photoIndex >= values->photoCount) {
        return;
    }
    if (values->selectedPhotos[photoIndex] == 0) {
        values->selectedPhotos[photoIndex] = 1;
        values->selectedCount++;
    } else {
        values->selectedPhotos[photoIndex] = 0;
        values->selectedCount--;
    }
    if (values->selectedCount == 0) {
        GallerySetSelectionMode(values, false);
    }
    GalleryUpdateSelectionIndicators(values);
}

static void GalleryScrollEventHandler(lv_event_t *event)
{
    GalleryPageValues_t *values;

    values = lv_event_get_user_data(event);
    GalleryUpdateSlots(values);
}

static void GalleryThumbnailEventHandler(lv_event_t *event)
{
    GalleryPageValues_t *values;
    lv_obj_t *thumbnail;
    lv_event_code_t eventCode;
    uintptr_t encodedIndex;
    uint32_t photoIndex;

    values = lv_event_get_user_data(event);
    eventCode = lv_event_get_code(event);
    if (eventCode == LV_EVENT_PRESSED) {
        values->longPressHandled = false;
        return;
    }
    thumbnail = lv_event_get_target(event);
    encodedIndex = (uintptr_t)lv_obj_get_user_data(thumbnail);
    if (encodedIndex == 0) {
        return;
    }
    photoIndex = (uint32_t)(encodedIndex - 1);
    if (eventCode == LV_EVENT_LONG_PRESSED) {
        values->longPressHandled = true;
        if (!values->selectionMode) {
            GallerySetSelectionMode(values, true);
        }
        GalleryTogglePhotoSelection(values, photoIndex);
        return;
    }
    if (values->longPressHandled) {
        values->longPressHandled = false;
        return;
    }
    if (values->selectionMode) {
        GalleryTogglePhotoSelection(values, photoIndex);
    } else {
        GalleryOpenFullScreen(values, photoIndex);
    }
}

static void GalleryBackButtonEventHandler(lv_event_t *event)
{
    UNUSED(event);
    EnterPreviousPage();
}

static void GalleryDeleteButtonEventHandler(lv_event_t *event)
{
#ifdef SIMULATOR
    UNUSED(event);
#else
    GalleryPageValues_t *values;
    lv_obj_t *background;
    uint32_t oldPhotoCount;
    uint32_t deletedCount;
    bool deleteReady;

    UNUSED(event);
    background = GetPageBackground();
    values = lv_obj_get_user_data(background);
    if ((values == NULL) || !values->selectionMode || (values->selectedCount == 0)) {
        return;
    }

    oldPhotoCount = values->photoCount;
    deleteReady = GalleryDeletePhotos(values->selectedPhotos, oldPhotoCount, &deletedCount);
    if (!deleteReady) {
        printf("gallery: one or more photos were not deleted\n");
    }
    if (deletedCount == 0) {
        return;
    }

    values->photoCount = GalleryGetCachedPhotoCount();
    memset(values->selectedPhotos, 0, oldPhotoCount);
    values->selectedCount = 0;
    GallerySetSelectionMode(values, false);
    lv_obj_delete(values->viewport);
    values->viewport = NULL;
    values->content = NULL;
    values->firstRow = UINT32_MAX;
    if (values->photoCount == 0) {
        GalleryCreateEmptyLabel("no photos");
    } else {
        GalleryCreateGrid(values);
    }
#endif
}

static void GalleryFullScreenEventHandler(lv_event_t *event)
{
    GalleryPageValues_t *values;

    values = lv_event_get_user_data(event);
    GalleryCloseFullScreen(values);
}

static void GalleryOpenFullScreen(GalleryPageValues_t *values, uint32_t photoIndex)
{
    char lvglPath[GALLERY_LVGL_PATH_SIZE];
    lv_obj_t *image;
    int32_t displayWidth;
    int32_t displayHeight;

    if ((values->fullScreen != NULL) || (photoIndex >= values->photoCount)) {
        return;
    }
    displayWidth = lv_display_get_horizontal_resolution(NULL);
    displayHeight = lv_display_get_vertical_resolution(NULL);
    GalleryBuildLvglPath(lvglPath, sizeof(lvglPath), GalleryGetPath(values, photoIndex));

    values->fullScreen = lv_obj_create(lv_screen_active());
    lv_obj_set_size(values->fullScreen, displayWidth, displayHeight);
    lv_obj_align(values->fullScreen, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_pad_all(values->fullScreen, 0, 0);
    lv_obj_set_style_border_width(values->fullScreen, 0, 0);
    lv_obj_set_style_radius(values->fullScreen, 0, 0);
    lv_obj_set_style_bg_color(values->fullScreen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(values->fullScreen, LV_OPA_COVER, 0);
    lv_obj_remove_flag(values->fullScreen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(values->fullScreen, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(values->fullScreen, GalleryFullScreenEventHandler, LV_EVENT_CLICKED, values);

    image = lv_image_create(values->fullScreen);
    lv_image_set_src(image, lvglPath);
    lv_obj_set_size(image, displayWidth, displayHeight);
    lv_image_set_inner_align(image, LV_IMAGE_ALIGN_CONTAIN);
    lv_obj_center(image);
    lv_obj_move_foreground(values->fullScreen);
}

static void GalleryCloseFullScreen(GalleryPageValues_t *values)
{
    if (values->fullScreen == NULL) {
        return;
    }
    lv_obj_delete(values->fullScreen);
    values->fullScreen = NULL;
}

static const char *GalleryGetPath(const GalleryPageValues_t *values, uint32_t photoIndex)
{
#ifdef SIMULATOR
    UNUSED(values);
    UNUSED(photoIndex);
    return "";
#else
    UNUSED(values);
    return GalleryGetCachedPhotoPath(photoIndex);
#endif
}

static void GalleryBuildLvglPath(char *destination, size_t destinationSize, const char *path)
{
    snprintf(destination, destinationSize, GALLERY_LVGL_DRIVE_PREFIX "%s", path);
}
