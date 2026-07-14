#include "drv_qspi.h"

#include "main.h"
#include "user_assert.h"

OSPI_HandleTypeDef hospi1;
OSPI_HandleTypeDef hospi2;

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

bool QspiInit(OSPI_HandleTypeDef *ospi, OCTOSPI_TypeDef *instance,
              const OSPI_InitTypeDef *config)
{
    OSPIM_CfgTypeDef ospiManagerConfig = {0};

    if ((ospi == NULL) || (config == NULL) ||
            ((instance != OCTOSPI1) && (instance != OCTOSPI2))) {
        return false;
    }

    ospi->Instance = instance;
    ospi->Init = *config;
    if (HAL_OSPI_Init(ospi) != HAL_OK) {
        return false;
    }

    if (instance == OCTOSPI1) {
        ospiManagerConfig.ClkPort = 1;
        ospiManagerConfig.NCSPort = 1;
        ospiManagerConfig.IOLowPort = HAL_OSPIM_IOPORT_1_LOW;
    } else {
        ospiManagerConfig.ClkPort = 2;
        ospiManagerConfig.NCSPort = 2;
        ospiManagerConfig.IOLowPort = HAL_OSPIM_IOPORT_2_LOW;
    }

    return HAL_OSPIM_Config(ospi, &ospiManagerConfig,
                            HAL_OSPI_TIMEOUT_DEFAULT_VALUE) == HAL_OK;
}
