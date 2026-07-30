#include "page.h"
#include "stdio.h"
#include "lvgl.h"
#include "camera.h"
#include "pages_declare.h"
#include "ui_msg.h"
#include "navigation_bar.h"
#ifndef SIMULATOR
#include "confirm_win.h"
#endif
#include "user_utils.h"
#include "user_memory.h"
#include "user_msg.h"
#ifndef SIMULATOR
#include "user_fs.h"
#endif
#include "play_music.h"
#ifndef SIMULATOR
#include "usb_task.h"
#endif

#ifndef SIMULATOR
#define CAMERA_MIN_FREE_SPACE_BYTES             (2 * 1024 * 1024)
#endif

typedef struct {
    bool localStorageActive;
} CameraPageValues_t;

static void CameraPageInit(void);
static void CameraPageDeinit(void);
static void CameraPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
#ifndef SIMULATOR
static bool CameraStorageSpaceReady(void);
static void CameraStorageWarningHandler(lv_event_t *event);
#endif

Page_t g_cameraPage = {
    .init = CameraPageInit,
    .deinit = CameraPageDeinit,
    .msgHandler = CameraPageMsgHandler,
    .fullScreen = false,
};

static void CameraPageInit(void)
{
    CameraPageValues_t *values;
    bool storageReady = true;

    values = SRAM_MALLOC(sizeof(CameraPageValues_t));
#ifndef SIMULATOR
    storageReady = UsbMscSuspendForLocalStorage();
#endif
    values->localStorageActive = storageReady;
    lv_obj_set_user_data(GetPageBackground(), values);
    if (!storageReady) {
        printf("camera storage unavailable\n");
        return;
    }
#ifndef SIMULATOR
    storageReady = CameraStorageSpaceReady();
    if (!storageReady) {
        return;
    }
#endif
    PubValueMsg(UI_MSG_CAMERA_START, CAMERA_MODE_PHOTO);
    PlayMusicPause();
}

static void CameraPageDeinit(void)
{
    CameraPageValues_t *values;
#ifndef SIMULATOR
    bool resumeReady;
#endif

    values = lv_obj_get_user_data(GetPageBackground());
#ifndef SIMULATOR
    if (values->localStorageActive) {
        resumeReady = UsbMscResumeFromLocalStorage();
        if (!resumeReady) {
            printf("camera usb storage resume failed\n");
        }
    }
#endif
    SRAM_FREE(values);
}

static void CameraPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(data);
    UNUSED(dataLen);
    UNUSED(code);
    //switch (code) {
    //default:
    //    break;
    //}
}

#ifndef SIMULATOR
static bool CameraStorageSpaceReady(void)
{
    ConfirmWin_t confirmWin = {0};
    lv_obj_t *pageBackground;
    FATFS *fileSystem;
    DWORD freeClusterCount;
    FRESULT result;
    uint32_t freeSpaceBytes;
    bool accessReady;

    accessReady = FsMcuAccessBegin();
    if (!accessReady) {
        printf("camera storage access failed\n");
        return false;
    }
    result = f_getfree("0:", &freeClusterCount, &fileSystem);
    FsMcuAccessEnd();
    if (result != FR_OK) {
        printf("camera storage capacity check failed, error=%u\n", (unsigned int)result);
        return false;
    }

#if FF_MAX_SS == FF_MIN_SS
    freeSpaceBytes = (uint32_t)freeClusterCount * fileSystem->csize * FF_MAX_SS;
#else
    freeSpaceBytes = (uint32_t)freeClusterCount * fileSystem->csize * fileSystem->ssize;
#endif
    printf("camera storage free space: %lu bytes\n", freeSpaceBytes);
    if (freeSpaceBytes >= CAMERA_MIN_FREE_SPACE_BYTES) {
        return true;
    }
    confirmWin.text = "Storage space is insufficient";
    confirmWin.singleOk = true;
    confirmWin.OkHandler = CameraStorageWarningHandler;
    pageBackground = GetPageBackground();
    lv_obj_update_layout(pageBackground);
    CreateConfirmWin(pageBackground, &confirmWin);
    return false;
}

static void CameraStorageWarningHandler(lv_event_t *event)
{
    lv_event_code_t code;

    code = lv_event_get_code(event);
    if (code == LV_EVENT_CLICKED) {
        EnterPreviousPage();
    }
}
#endif
