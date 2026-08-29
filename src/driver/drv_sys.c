#include "drv_sys.h"

#include "drv_flash.h"
#include "drv_adc.h"
#include "drv_psram.h"
#include "hardware_version.h"
#include "stm32h7xx_hal.h"
#include "software_version.h"
#include "user_assert.h"

#include <stdio.h>

static void PrintLastResetReason(void)
{
    uint32_t rsr = RCC->RSR;
    bool hasReason = false;

    printf("reset rsr:0x%08lX\n", (unsigned long)rsr);
    printf("last reset reason:");

    if ((rsr & RCC_RSR_LPWRRSTF) != 0U) {
        printf(" LPWR");
        hasReason = true;
    }
    if ((rsr & RCC_RSR_WWDG1RSTF) != 0U) {
        printf(" WWDG");
        hasReason = true;
    }
    if ((rsr & RCC_RSR_IWDG1RSTF) != 0U) {
        printf(" IWDG");
        hasReason = true;
    }
    if ((rsr & RCC_RSR_SFTRSTF) != 0U) {
        printf(" SOFT");
        hasReason = true;
    }
    if ((rsr & RCC_RSR_PORRSTF) != 0U) {
        printf(" POR");
        hasReason = true;
    }
    if ((rsr & RCC_RSR_PINRSTF) != 0U) {
        printf(" PIN");
        hasReason = true;
    }
    if ((rsr & RCC_RSR_BORRSTF) != 0U) {
        printf(" BOR");
        hasReason = true;
    }
    if (!hasReason) {
        printf(" unknown");
    }
    printf("\n");
}

void PrintSystemInfo(void)
{
    int32_t temperatureCx10;

    printf("prism_h7\n");
    printf("compiler:");
#ifdef __ARMCC_VERSION
    printf("ARMCC\n");
#elif defined(__ICCARM__)
    printf("ICCARM\n");
#elif defined(__GNUC__)
    printf("GNUC\n");
#else
    printf("unknown\n");
#endif
    printf("sys clock:%luHz\n", (unsigned long)HAL_RCC_GetSysClockFreq());
    printf("hclk:%luHz\n", (unsigned long)HAL_RCC_GetHCLKFreq());
    printf("pclk1:%luHz\n", (unsigned long)HAL_RCC_GetPCLK1Freq());
    printf("pclk2:%luHz\n", (unsigned long)HAL_RCC_GetPCLK2Freq());
    printf("build time:%s\n", GetBuildTime());
    printf("software version=%s\n", GetSoftwareVersionString());
    printf("hardware version=%s\n", GetHardwareVersionString());
    temperatureCx10 = GetMcuTemperatureCx10();
    printf("mcu temperature=%ld.%ldC\n", (long)(temperatureCx10 / 10),
           (long)(temperatureCx10 >= 0 ? temperatureCx10 % 10 :
                  -(temperatureCx10 % 10)));
    PrintLastResetReason();
}

void MpuConfig(void)
{
    MPU_Region_InitTypeDef MPU_InitStruct = {0};

    HAL_MPU_Disable();

    MPU_InitStruct.Enable = MPU_REGION_ENABLE;
    MPU_InitStruct.Number = MPU_REGION_NUMBER0;
    MPU_InitStruct.BaseAddress = 0x0;
    MPU_InitStruct.Size = MPU_REGION_SIZE_4GB;
    MPU_InitStruct.SubRegionDisable = 0x87;
    MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL0;
    MPU_InitStruct.AccessPermission = MPU_REGION_NO_ACCESS;
    MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
    MPU_InitStruct.IsShareable = MPU_ACCESS_SHAREABLE;
    MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
    MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;

    HAL_MPU_ConfigRegion(&MPU_InitStruct);

    /* FMC bank 1 is a memory-mapped ILI9488, so it must bypass the caches. */
    MPU_InitStruct.Enable = MPU_REGION_ENABLE;
    MPU_InitStruct.Number = MPU_REGION_NUMBER1;
    MPU_InitStruct.BaseAddress = 0x60000000U;
    MPU_InitStruct.Size = MPU_REGION_SIZE_64MB;
    MPU_InitStruct.SubRegionDisable = 0x00;
    MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL0;
    MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
    MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
    MPU_InitStruct.IsShareable = MPU_ACCESS_SHAREABLE;
    MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
    MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;

    HAL_MPU_ConfigRegion(&MPU_InitStruct);

    /* OCTOSPI2 exposes the PSRAM as non-cacheable memory at 0x70000000. */
    MPU_InitStruct.Enable = MPU_REGION_ENABLE;
    MPU_InitStruct.Number = MPU_REGION_NUMBER2;
    MPU_InitStruct.BaseAddress = PSRAM_BASE_ADDRESS;
    MPU_InitStruct.Size = MPU_REGION_SIZE_8MB;
    MPU_InitStruct.SubRegionDisable = 0x00;
    MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL0;
    MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
    MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
    MPU_InitStruct.IsShareable = MPU_ACCESS_SHAREABLE;
    MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
    MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;

    HAL_MPU_ConfigRegion(&MPU_InitStruct);

    /* OCTOSPI1 exposes the NOR flash as read-only memory at 0x90000000. */
    MPU_InitStruct.Enable = MPU_REGION_ENABLE;
    MPU_InitStruct.Number = MPU_REGION_NUMBER3;
    MPU_InitStruct.BaseAddress = FLASH_BASE_ADDRESS;
    MPU_InitStruct.Size = MPU_REGION_SIZE_16MB;
    MPU_InitStruct.SubRegionDisable = 0x00;
    MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL1;
    MPU_InitStruct.AccessPermission = MPU_REGION_PRIV_RO_URO;
    MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
    MPU_InitStruct.IsShareable = MPU_ACCESS_NOT_SHAREABLE;
    MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
    MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;

    HAL_MPU_ConfigRegion(&MPU_InitStruct);

    /* DMA1 writes the USART1 circular buffer in non-cacheable normal D2 SRAM. */
    MPU_InitStruct.Enable = MPU_REGION_ENABLE;
    MPU_InitStruct.Number = MPU_REGION_NUMBER4;
    MPU_InitStruct.BaseAddress = 0x30000000;
    MPU_InitStruct.Size = MPU_REGION_SIZE_32KB;
    MPU_InitStruct.SubRegionDisable = 0x00;
    MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL1;
    MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
    MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
    MPU_InitStruct.IsShareable = MPU_ACCESS_SHAREABLE;
    MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
    MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;

    HAL_MPU_ConfigRegion(&MPU_InitStruct);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}

void SystemClockConfig(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
    RCC_PeriphCLKInitTypeDef peripheralClockInit = {0};
    bool cpuFreqBoostEnabled;

    HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0);
    while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {
    }

    cpuFreqBoostEnabled = (FLASH->OPTSR2_CUR &
                           FLASH_OPTSR2_CPUFREQ_BOOST) != 0;

    RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI |
                                       RCC_OSCILLATORTYPE_HSE |
                                       RCC_OSCILLATORTYPE_HSI48;
    RCC_OscInitStruct.HSEState = RCC_HSE_ON;
    RCC_OscInitStruct.HSIState = RCC_HSI_DIV1;
    RCC_OscInitStruct.HSI48State = RCC_HSI48_ON;
    RCC_OscInitStruct.HSICalibrationValue = 64;
    RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    RCC_OscInitStruct.PLL.PLLM = 1;
    if (cpuFreqBoostEnabled) {
        RCC_OscInitStruct.PLL.PLLN = 68;
        RCC_OscInitStruct.PLL.PLLFRACN = 6144;
    } else {
        RCC_OscInitStruct.PLL.PLLN = 65;
        RCC_OscInitStruct.PLL.PLLFRACN = 0;
    }
    RCC_OscInitStruct.PLL.PLLP = 1;
    RCC_OscInitStruct.PLL.PLLQ = 5;
    RCC_OscInitStruct.PLL.PLLR = 2;
    RCC_OscInitStruct.PLL.PLLRGE = RCC_PLL1VCIRANGE_3;
    RCC_OscInitStruct.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
    ASSERT(HAL_RCC_OscConfig(&RCC_OscInitStruct) == HAL_OK);

    RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                                  | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2
                                  | RCC_CLOCKTYPE_D3PCLK1 | RCC_CLOCKTYPE_D1PCLK1;
    RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.SYSCLKDivider = RCC_SYSCLK_DIV1;
    RCC_ClkInitStruct.AHBCLKDivider = RCC_HCLK_DIV2;
    RCC_ClkInitStruct.APB3CLKDivider = RCC_APB3_DIV2;
    RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV2;
    RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV2;
    RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV2;

    ASSERT(HAL_RCC_ClockConfig(&RCC_ClkInitStruct,
                               FLASH_LATENCY_3) == HAL_OK);

    peripheralClockInit.PeriphClockSelection = RCC_PERIPHCLK_USART1 | RCC_PERIPHCLK_ADC | RCC_PERIPHCLK_SPI2;
    peripheralClockInit.PLL2.PLL2M = 1;
    peripheralClockInit.PLL2.PLL2N = 45;
    peripheralClockInit.PLL2.PLL2P = 2;
    peripheralClockInit.PLL2.PLL2Q = 2;
    peripheralClockInit.PLL2.PLL2R = 2;
    peripheralClockInit.PLL2.PLL2RGE = RCC_PLL2VCIRANGE_3;
    peripheralClockInit.PLL2.PLL2VCOSEL = RCC_PLL2VCOWIDE;
    peripheralClockInit.PLL2.PLL2FRACN = 0;
    peripheralClockInit.Usart16ClockSelection = RCC_USART16910CLKSOURCE_PLL2;
    peripheralClockInit.AdcClockSelection = RCC_ADCCLKSOURCE_PLL2;
    peripheralClockInit.Spi123ClockSelection = RCC_SPI123CLKSOURCE_PLL2;
    ASSERT(HAL_RCCEx_PeriphCLKConfig(&peripheralClockInit) == HAL_OK);
    HAL_RCC_MCOConfig(RCC_MCO1, RCC_MCO1SOURCE_HSI48, RCC_MCODIV_2);

    __HAL_RCC_SYSCFG_CLK_ENABLE();
    HAL_NVIC_SetPriority(PendSV_IRQn, 15, 0);
}
