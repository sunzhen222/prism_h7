#include "page.h"
#include "stdio.h"
#include "lvgl.h"
#include "pages_declare.h"
#include "ui_msg.h"
#include "navigation_bar.h"
#include "user_utils.h"
#include "user_memory.h"
#include "user_msg.h"
#include "play_music.h"

typedef struct {
    lv_obj_t *testLabel;
} CameraPageValues_t;

static void CameraPageInit(void);
static void CameraPageDeinit(void);
static void CameraPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);

Page_t g_cameraPage = {
    .init = CameraPageInit,
    .deinit = CameraPageDeinit,
    .msgHandler = CameraPageMsgHandler,
    .fullScreen = false,
};

static void CameraPageInit(void)
{
    CameraPageValues_t *values = SRAM_MALLOC(sizeof(CameraPageValues_t));
    lv_obj_set_user_data(GetPageBackground(), values);
    PubValueMsg(UI_MSG_CAMERA_START, 0);
    PlayMusicPause();
}

static void CameraPageDeinit(void)
{
    CameraPageValues_t *values = lv_obj_get_user_data(GetPageBackground());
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
