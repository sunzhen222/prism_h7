#include "startup_task.h"

#include "cmsis_os2.h"
#include "stm32h7xx_hal.h"
#include "startup.h"
#include "user_assert.h"

static void StartupTask(void *argument);

static osThreadId_t g_startupTaskId;

void CreateStartupTask(void)
{
    const osThreadAttr_t startupTaskAttributes = {
        .name = "StartupTask",
        .stack_size = 4096,
        .priority = osPriorityNormal,
    };

    g_startupTaskId = osThreadNew(StartupTask, NULL, &startupTaskAttributes);
    ASSERT(g_startupTaskId != NULL);
}

static void StartupTask(void *argument)
{
    (void)argument;

    Startup();
    osThreadExit();
}
