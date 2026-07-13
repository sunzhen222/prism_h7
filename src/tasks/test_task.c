#include "test_task.h"

#include <stdio.h>

#include "cmsis_os2.h"
#include "main.h"

static void TestTask(void *argument);

static osThreadId_t g_testTaskId;

void CreateTestTask(void)
{
    const osThreadAttr_t testTaskAttributes = {
        .name = "TestTask",
        .stack_size = 1024,
        .priority = osPriorityNormal,
    };

    g_testTaskId = osThreadNew(TestTask, NULL, &testTaskAttributes);
    if (g_testTaskId == NULL) {
        Error_Handler();
    }
}

static void TestTask(void *argument)
{
    uint32_t count = 0;

    (void)argument;

    for (;;) {
        osDelay(1000);
        HAL_GPIO_TogglePin(GPIOF, GPIO_PIN_6);
        printf("test count %lu\n", (unsigned long)count++);
    }
}
