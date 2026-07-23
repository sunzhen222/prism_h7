#include "ui_task.h"

#include "cmsis_os2.h"
#include "device_settings.h"
#include "drv_lcd.h"
#include "lv_port_disp.h"
#include "lv_port_indev.h"
#include "lv_theme_pocket.h"
#include "page.h"
#include "pages_declare.h"
#include "status_bar.h"
#include "ui_font.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_msg.h"
#include "camera.h"

#define LVGL_TICK_PERIOD_MS 5

static void UiTask(void *argument);
static void LvglTickTimer(void *argument);

static osThreadId_t g_uiTaskId;
static osTimerId_t g_lvglTickTimerId;

void CreateUiTask(void)
{
    const osThreadAttr_t uiTaskAttributes = {
        .name = "UiTask",
        .stack_size = 16 * 1024,
        .priority = osPriorityHigh,
    };

    g_uiTaskId = osThreadNew(UiTask, NULL, &uiTaskAttributes);
    ASSERT(g_uiTaskId != NULL);

    g_lvglTickTimerId = osTimerNew(LvglTickTimer, osTimerPeriodic, NULL, NULL);
    ASSERT(g_lvglTickTimerId != NULL);
    ASSERT(osTimerStart(g_lvglTickTimerId, LVGL_TICK_PERIOD_MS) == osOK);
}

static void UiTask(void *argument)
{
    Message_t message;
    lv_display_t *display;
    lv_theme_t *theme;
    uint32_t startTick = 0;

    (void)argument;
    CameraInit();
    lv_init();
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
                HandleCurrentPageMsg(message.value, message.buffer,
                                     message.length);
                HandleStatusBarMsg(message.value, message.buffer,
                                   message.length);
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
                StartCamera();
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

static void LvglTickTimer(void *argument)
{
    (void)argument;
    lv_tick_inc(LVGL_TICK_PERIOD_MS);
}
