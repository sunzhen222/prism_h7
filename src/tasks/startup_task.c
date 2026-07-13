#include "startup_task.h"

#include "cmsis_os2.h"
#include "main.h"
#include "startup.h"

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
    if (g_startupTaskId == NULL) {
        Error_Handler();
    }
}

static void StartupTask(void *argument)
{
    (void)argument;

    Startup();
    osThreadExit();
}
