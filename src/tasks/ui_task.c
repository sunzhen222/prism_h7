#include "ui_task.h"

#include "cmsis_os2.h"
#include "lv_port_disp.h"
#include "lv_port_indev.h"
#include "lvgl.h"
#include "user_assert.h"
#include "widgets/lv_demo_widgets.h"

#define LVGL_TICK_PERIOD_MS 5U

static void UiTask(void *argument);
static void LvglTickTimer(void *argument);

static osThreadId_t g_uiTaskId;
static osTimerId_t g_lvglTickTimerId;

void CreateUiTask(void)
{
    const osThreadAttr_t uiTaskAttributes = {
        .name = "UiTask",
        .stack_size = 16U * 1024U,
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
    (void)argument;

    lv_init();
    LvPortDispInit();
    LvPortIndevInit();
    lv_demo_widgets();

    for (;;) {
        uint32_t delay = lv_timer_handler();

        if (delay < 1U) {
            delay = 1U;
        } else if (delay > 20U) {
            delay = 20U;
        }
        osDelay(delay);
    }
}

static void LvglTickTimer(void *argument)
{
    (void)argument;
    lv_tick_inc(LVGL_TICK_PERIOD_MS);
}
