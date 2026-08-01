#include "ui_task.h"

#include "cmsis_os2.h"
#include "device_settings.h"
#include "drv_lcd.h"
#include "lv_port_disp.h"
#include "lv_port_indev.h"
#include "lv_theme_pocket.h"
#include "loading_spinner.h"
#include "stm32h7xx_hal.h"
#include "page.h"
#include "pages_declare.h"
#include "status_bar.h"
#include "ui_font.h"
#include "ui_msg_code.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_msg.h"
#include "camera.h"

static void UiTask(void *argument);
static bool HandleLoadingSpinnerMsg(uint32_t code, void *data, uint32_t dataLen);

static osThreadId_t g_uiTaskId;
static lv_obj_t *g_loadingSpinner;

void CreateUiTask(void)
{
    const osThreadAttr_t uiTaskAttributes = {
        .name = "UiTask",
        .stack_size = 16 * 1024,
        .priority = osPriorityHigh,
    };

    g_uiTaskId = osThreadNew(UiTask, NULL, &uiTaskAttributes);
    ASSERT(g_uiTaskId != NULL);
}

static void UiTask(void *argument)
{
    Message_t message;
    lv_display_t *display;
    lv_theme_t *theme;
    uint32_t startTick = 0;
    bool loadingSpinnerMsg;

    (void)argument;
    CameraInit();
    lv_init();
    lv_tick_set_cb(HAL_GetTick);
    UiFontInit();
    LvPortDispInit();
    LvPortIndevInit();
    display = lv_display_get_default();
    theme = lv_theme_pocket_init(display);
    lv_display_set_theme(display, theme);

    CreateStatusBar();
    EnterNewPage(&g_homePage);
    SetLcdBackLight(0);

    while (1) {
        if (osMessageQueueGet(g_uiQueue, &message, NULL, 10) == osOK) {
            switch (message.id) {
            case UI_MSG_USER_EVENT:
                loadingSpinnerMsg = HandleLoadingSpinnerMsg(message.value, message.buffer, message.length);
                if (!loadingSpinnerMsg) {
                    HandleCurrentPageMsg(message.value, message.buffer, message.length);
                    HandleStatusBarMsg(message.value, message.buffer, message.length);
                }
                break;

            case UI_MSG_HOME:
                BackToRootPage();
                break;

            case UI_MSG_REFRESH:
                lv_obj_invalidate(lv_screen_active());
                lv_refr_now(display);
                break;

            case UI_MSG_RELOAD_THEME:
                theme = lv_theme_pocket_init(display);
                lv_display_set_theme(display, theme);
                break;

            case UI_MSG_CAMERA_START:
                osDelay(10);
                StartCamera((CameraMode_t)message.value);
                break;
            case UI_MSG_CAMERA_STOP:
                osDelay(10);
                StopCamera();
                break;
            case UI_MSG_CAMERA_PROCESS:
                CameraProcess();
                break;

            default:
                break;
            }
            SRAM_FREE(message.buffer);
        }

        if (!CameraIsWorking()) {
            lv_timer_handler();
        }
        if (startTick < 10) {
            startTick++;
            if (startTick == 10) {
                SetLcdBackLight(DeviceSettingsGetBrightness());
            }
        }
    }
}

static bool HandleLoadingSpinnerMsg(uint32_t code, void *data, uint32_t dataLen)
{
    const char *text;
    bool validText;

    if (code == UI_MSG_CODE_LOADING_SHOW) {
        if (g_loadingSpinner != NULL) {
            DeleteLoadingSpinner(g_loadingSpinner);
            g_loadingSpinner = NULL;
        }
        validText = (data != NULL) && (dataLen > 0) &&
                    (((const char *)data)[dataLen - 1] == '\0');
        if (validText) {
            text = data;
        } else {
            text = "";
        }
        g_loadingSpinner = CreateLoadingSpinner(lv_screen_active(), 0, text);
        return true;
    }

    if (code == UI_MSG_CODE_LOADING_HIDE) {
        if (g_loadingSpinner != NULL) {
            DeleteLoadingSpinner(g_loadingSpinner);
            g_loadingSpinner = NULL;
        }
        return true;
    }
    return false;
}
