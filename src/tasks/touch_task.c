#include "touch_task.h"

#include "cmsis_os2.h"
#include "lock_screen.h"
#include "user_assert.h"
#include "user_msg.h"
#include "string.h"

static void TouchTask(void *argument);
static void TouchIntHandler(void);

static osThreadId_t g_touchTaskId;
static osSemaphoreId_t g_touchSemaphore;
static TouchStatus_t g_touchStatus;

void CreateTouchTask(void)
{
    const osThreadAttr_t touchTaskAttributes = {
        .name = "TouchTask",
        .stack_size = 1024U,
        .priority = osPriorityHigh7,
    };

    g_touchSemaphore = osSemaphoreNew(20U, 0U, NULL);
    ASSERT(g_touchSemaphore != NULL);

    g_touchTaskId = osThreadNew(TouchTask, NULL, &touchTaskAttributes);
    ASSERT(g_touchTaskId != NULL);
}

TouchStatus_t *GetTouchStatus(void)
{
    return &g_touchStatus;
}

static void TouchTask(void *argument)
{
    uint32_t waitTime;

    (void)argument;

    TouchInit(TouchIntHandler);
    osDelay(50U);

    for (;;) {
        TouchStatus_t status;
        waitTime = g_touchStatus.touch ? 1000U : osWaitForever;
        osSemaphoreAcquire(g_touchSemaphore, waitTime);
        ClearLockScreenTime();
        if (IsScreenLocked()) {
            PubValueMsg(BACKGROUND_MSG_UNLOCK_SCREEN, 0);
            if (TouchGetStatus(&status) == 0) {
                memset(&g_touchStatus, 0, sizeof(g_touchStatus));
            }
        } else {
            if (TouchGetStatus(&status) == 0) {
                memcpy(&g_touchStatus, &status, sizeof(g_touchStatus));
            }
        }

    }
}

static void TouchIntHandler(void)
{
    osSemaphoreRelease(g_touchSemaphore);
}
