#include "main.h"

#include "cmsis_os2.h"
#include "drv_sys.h"
#include "startup_task.h"

int main(void)
{
    MpuConfig();
    HAL_Init();
    SystemClockConfig();

    osKernelInitialize();
    CreateStartupTask();
    osKernelStart();

    Error_Handler();
    return 0;
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM2) {
        HAL_IncTick();
    }
}

void Error_Handler(void)
{
    __disable_irq();
    for (;;) {
    }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
    (void)file;
    (void)line;
}
#endif
