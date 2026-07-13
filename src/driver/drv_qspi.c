#include "drv_qspi.h"

#include "main.h"

OSPI_HandleTypeDef hospi1;
OSPI_HandleTypeDef hospi2;

static void Octospi1Init(void);
static void Octospi2Init(void);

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
    if (HAL_OSPI_Init(&hospi1) != HAL_OK) {
        Error_Handler();
    }

    ospiManagerConfig.ClkPort = 1;
    ospiManagerConfig.NCSPort = 1;
    ospiManagerConfig.IOLowPort = HAL_OSPIM_IOPORT_1_LOW;
    if (HAL_OSPIM_Config(&hospi1, &ospiManagerConfig, HAL_OSPI_TIMEOUT_DEFAULT_VALUE) != HAL_OK) {
        Error_Handler();
    }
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
    if (HAL_OSPI_Init(&hospi2) != HAL_OK) {
        Error_Handler();
    }

    ospiManagerConfig.ClkPort = 2;
    ospiManagerConfig.NCSPort = 2;
    ospiManagerConfig.IOLowPort = HAL_OSPIM_IOPORT_2_LOW;
    if (HAL_OSPIM_Config(&hospi2, &ospiManagerConfig, HAL_OSPI_TIMEOUT_DEFAULT_VALUE) != HAL_OK) {
        Error_Handler();
    }
}
