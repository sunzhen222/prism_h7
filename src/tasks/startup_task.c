#include "startup_task.h"

#include "cmsis_os2.h"
#include "main.h"
#include "usb_device.h"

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

    MX_USB_DEVICE_Init();
    uint32_t count = 0;
    for (;;) {
        osDelay(1000);
        HAL_GPIO_TogglePin(GPIOF, GPIO_PIN_6);
        printf("test count %ld\n", count++);
    }
}
