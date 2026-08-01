#include "stm32h7xx_hal.h"

#include "cmsis_os2.h"
#include "drv_sys.h"
#include "startup_task.h"
#include "user_assert.h"

int main(void)
{
    MpuConfig();
    HAL_Init();
    SystemClockConfig();

    osKernelInitialize();
    CreateStartupTask();
    ASSERT(osKernelStart() == osOK);

    return 0;
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM2) {
        HAL_IncTick();
    }
}
