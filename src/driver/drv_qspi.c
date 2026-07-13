#include "drv_qspi.h"

#include "main.h"
#include "user_assert.h"

OSPI_HandleTypeDef hospi1;
OSPI_HandleTypeDef hospi2;

static void Octospi1Init(void);
static void Octospi2Init(void);

void HAL_OSPI_MspInit(OSPI_HandleTypeDef *ospi)
{
    GPIO_InitTypeDef gpioInit = {0};
    RCC_PeriphCLKInitTypeDef clockInit = {0};

    if ((ospi->Instance != OCTOSPI1) && (ospi->Instance != OCTOSPI2)) {
        return;
    }

    clockInit.PeriphClockSelection = RCC_PERIPHCLK_OSPI;
    clockInit.OspiClockSelection = RCC_OSPICLKSOURCE_D1HCLK;
    ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);
    __HAL_RCC_OCTOSPIM_CLK_ENABLE();

    if (ospi->Instance == OCTOSPI1) {
        __HAL_RCC_OSPI1_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();
        __HAL_RCC_GPIOB_CLK_ENABLE();
        __HAL_RCC_GPIOD_CLK_ENABLE();
        __HAL_RCC_GPIOG_CLK_ENABLE();

        gpioInit.Pin = GPIO_PIN_1;
        gpioInit.Mode = GPIO_MODE_AF_PP;
        gpioInit.Pull = GPIO_NOPULL;
        gpioInit.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
        gpioInit.Alternate = GPIO_AF9_OCTOSPIM_P1;
        HAL_GPIO_Init(GPIOA, &gpioInit);

        gpioInit.Pin = GPIO_PIN_2 | GPIO_PIN_3;
        gpioInit.Alternate = GPIO_AF6_OCTOSPIM_P1;
        HAL_GPIO_Init(GPIOA, &gpioInit);

        gpioInit.Pin = GPIO_PIN_2;
        gpioInit.Alternate = GPIO_AF9_OCTOSPIM_P1;
        HAL_GPIO_Init(GPIOB, &gpioInit);

        gpioInit.Pin = GPIO_PIN_12;
        HAL_GPIO_Init(GPIOD, &gpioInit);

        gpioInit.Pin = GPIO_PIN_6;
        gpioInit.Alternate = GPIO_AF10_OCTOSPIM_P1;
        HAL_GPIO_Init(GPIOG, &gpioInit);
    } else {
        __HAL_RCC_OSPI2_CLK_ENABLE();
        __HAL_RCC_GPIOF_CLK_ENABLE();
        __HAL_RCC_GPIOG_CLK_ENABLE();

        gpioInit.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3
                       | GPIO_PIN_4;
        gpioInit.Mode = GPIO_MODE_AF_PP;
        gpioInit.Pull = GPIO_NOPULL;
        gpioInit.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
        gpioInit.Alternate = GPIO_AF9_OCTOSPIM_P2;
        HAL_GPIO_Init(GPIOF, &gpioInit);

        gpioInit.Pin = GPIO_PIN_12;
        gpioInit.Alternate = GPIO_AF3_OCTOSPIM_P2;
        HAL_GPIO_Init(GPIOG, &gpioInit);
    }
}

void QspiInit(void)
{
    Octospi1Init();
    Octospi2Init();
}

static void Octospi1Init(void)
{
    OSPIM_CfgTypeDef ospiManagerConfig = {0};

    hospi1.Instance = OCTOSPI1;
    hospi1.Init.FifoThreshold = 1;
    hospi1.Init.DualQuad = HAL_OSPI_DUALQUAD_DISABLE;
    hospi1.Init.MemoryType = HAL_OSPI_MEMTYPE_MICRON;
    hospi1.Init.DeviceSize = 32;
    hospi1.Init.ChipSelectHighTime = 1;
    hospi1.Init.FreeRunningClock = HAL_OSPI_FREERUNCLK_DISABLE;
    hospi1.Init.ClockMode = HAL_OSPI_CLOCK_MODE_0;
    hospi1.Init.WrapSize = HAL_OSPI_WRAP_NOT_SUPPORTED;
    hospi1.Init.ClockPrescaler = 1;
    hospi1.Init.SampleShifting = HAL_OSPI_SAMPLE_SHIFTING_NONE;
    hospi1.Init.DelayHoldQuarterCycle = HAL_OSPI_DHQC_DISABLE;
    hospi1.Init.ChipSelectBoundary = 0;
    hospi1.Init.DelayBlockBypass = HAL_OSPI_DELAY_BLOCK_BYPASSED;
    hospi1.Init.MaxTran = 0;
    hospi1.Init.Refresh = 0;
    ASSERT(HAL_OSPI_Init(&hospi1) == HAL_OK);

    ospiManagerConfig.ClkPort = 1;
    ospiManagerConfig.NCSPort = 1;
    ospiManagerConfig.IOLowPort = HAL_OSPIM_IOPORT_1_LOW;
    ASSERT(HAL_OSPIM_Config(&hospi1, &ospiManagerConfig,
                            HAL_OSPI_TIMEOUT_DEFAULT_VALUE) == HAL_OK);
}

static void Octospi2Init(void)
{
    OSPIM_CfgTypeDef ospiManagerConfig = {0};

    hospi2.Instance = OCTOSPI2;
    hospi2.Init.FifoThreshold = 1;
    hospi2.Init.DualQuad = HAL_OSPI_DUALQUAD_DISABLE;
    hospi2.Init.MemoryType = HAL_OSPI_MEMTYPE_MICRON;
    hospi2.Init.DeviceSize = 32;
    hospi2.Init.ChipSelectHighTime = 1;
    hospi2.Init.FreeRunningClock = HAL_OSPI_FREERUNCLK_DISABLE;
    hospi2.Init.ClockMode = HAL_OSPI_CLOCK_MODE_0;
    hospi2.Init.WrapSize = HAL_OSPI_WRAP_NOT_SUPPORTED;
    hospi2.Init.ClockPrescaler = 1;
    hospi2.Init.SampleShifting = HAL_OSPI_SAMPLE_SHIFTING_NONE;
    hospi2.Init.DelayHoldQuarterCycle = HAL_OSPI_DHQC_DISABLE;
    hospi2.Init.ChipSelectBoundary = 0;
    hospi2.Init.DelayBlockBypass = HAL_OSPI_DELAY_BLOCK_BYPASSED;
    hospi2.Init.MaxTran = 0;
    hospi2.Init.Refresh = 0;
    ASSERT(HAL_OSPI_Init(&hospi2) == HAL_OK);

    ospiManagerConfig.ClkPort = 2;
    ospiManagerConfig.NCSPort = 2;
    ospiManagerConfig.IOLowPort = HAL_OSPIM_IOPORT_2_LOW;
    ASSERT(HAL_OSPIM_Config(&hospi2, &ospiManagerConfig,
                            HAL_OSPI_TIMEOUT_DEFAULT_VALUE) == HAL_OK);
}
