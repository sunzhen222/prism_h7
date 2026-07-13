#include "drv_fmc.h"

#include "main.h"
#include "user_assert.h"

SRAM_HandleTypeDef hsram1;

void HAL_SRAM_MspInit(SRAM_HandleTypeDef *sram)
{
    static uint32_t initialized;
    GPIO_InitTypeDef gpioInit = {0};
    RCC_PeriphCLKInitTypeDef clockInit = {0};

    (void)sram;
    if (initialized != 0U) {
        return;
    }
    initialized = 1U;

    clockInit.PeriphClockSelection = RCC_PERIPHCLK_FMC;
    clockInit.FmcClockSelection = RCC_FMCCLKSOURCE_D1HCLK;
    ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);

    __HAL_RCC_FMC_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();

    gpioInit.Pin = GPIO_PIN_0;
    gpioInit.Mode = GPIO_MODE_AF_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpioInit.Alternate = GPIO_AF1_FMC;
    HAL_GPIO_Init(GPIOC, &gpioInit);

    gpioInit.Pin = GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10
                   | GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14;
    gpioInit.Alternate = GPIO_AF12_FMC;
    HAL_GPIO_Init(GPIOE, &gpioInit);

    gpioInit.Pin = GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11
                   | GPIO_PIN_14 | GPIO_PIN_15 | GPIO_PIN_0 | GPIO_PIN_1
                   | GPIO_PIN_4 | GPIO_PIN_5;
    HAL_GPIO_Init(GPIOD, &gpioInit);

    gpioInit.Pin = GPIO_PIN_7;
    gpioInit.Alternate = GPIO_AF9_FMC;
    HAL_GPIO_Init(GPIOC, &gpioInit);
}

void FmcInit(void)
{
    FMC_NORSRAM_TimingTypeDef readTiming = {0};
    FMC_NORSRAM_TimingTypeDef writeTiming = {0};

    hsram1.Instance = FMC_NORSRAM_DEVICE;
    hsram1.Extended = FMC_NORSRAM_EXTENDED_DEVICE;
    hsram1.Init.NSBank = FMC_NORSRAM_BANK1;
    hsram1.Init.DataAddressMux = FMC_DATA_ADDRESS_MUX_DISABLE;
    hsram1.Init.MemoryType = FMC_MEMORY_TYPE_SRAM;
    hsram1.Init.MemoryDataWidth = FMC_NORSRAM_MEM_BUS_WIDTH_16;
    hsram1.Init.BurstAccessMode = FMC_BURST_ACCESS_MODE_DISABLE;
    hsram1.Init.WaitSignalPolarity = FMC_WAIT_SIGNAL_POLARITY_LOW;
    hsram1.Init.WaitSignalActive = FMC_WAIT_TIMING_BEFORE_WS;
    hsram1.Init.WriteOperation = FMC_WRITE_OPERATION_ENABLE;
    hsram1.Init.WaitSignal = FMC_WAIT_SIGNAL_DISABLE;
    hsram1.Init.ExtendedMode = FMC_EXTENDED_MODE_ENABLE;
    hsram1.Init.AsynchronousWait = FMC_ASYNCHRONOUS_WAIT_DISABLE;
    hsram1.Init.WriteBurst = FMC_WRITE_BURST_DISABLE;
    hsram1.Init.ContinuousClock = FMC_CONTINUOUS_CLOCK_SYNC_ONLY;
    hsram1.Init.WriteFifo = FMC_WRITE_FIFO_ENABLE;
    hsram1.Init.PageSize = FMC_PAGE_SIZE_NONE;

    /*
     * FMC is clocked at 200 MHz. Keep reads conservative and use separate
     * write timings that satisfy the ILI9488 40 ns minimum write cycle.
     */
    readTiming.AddressSetupTime = 15;
    readTiming.AddressHoldTime = 1;
    readTiming.DataSetupTime = 90;
    readTiming.BusTurnAroundDuration = 1;
    readTiming.CLKDivision = 16;
    readTiming.DataLatency = 17;
    readTiming.AccessMode = FMC_ACCESS_MODE_A;

    writeTiming.AddressSetupTime = 4;
    writeTiming.AddressHoldTime = 1;
    writeTiming.DataSetupTime = 6;
    writeTiming.BusTurnAroundDuration = 1;
    writeTiming.CLKDivision = 16;
    writeTiming.DataLatency = 17;
    writeTiming.AccessMode = FMC_ACCESS_MODE_A;

    ASSERT(HAL_SRAM_Init(&hsram1, &readTiming, &writeTiming) == HAL_OK);
}
