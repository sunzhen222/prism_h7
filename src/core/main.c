#include "main.h"

#include "cmsis_os2.h"
#include "drv_dcmi.h"
#include "drv_dfsdm.h"
#include "drv_fmc.h"
#include "drv_gpio.h"
#include "drv_i2c.h"
#include "drv_i2s.h"
#include "drv_lcd.h"
#include "drv_qspi.h"
#include "drv_sys.h"
#include "drv_uart.h"
#include "startup_task.h"

int main(void)
{
    MpuConfig();
    HAL_Init();
    SystemClockConfig();
    UartInit();

    GpioInit();
    DcmiInit();
    DfsdmInit();
    FmcInit();
    LcdInit();
    I2cInit();
    I2sInit();
    QspiInit();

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
