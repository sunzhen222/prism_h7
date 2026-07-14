#include "drv_qspi.h"

#include "main.h"
#include "user_assert.h"

OSPI_HandleTypeDef hospi1;
OSPI_HandleTypeDef hospi2;

static void QspiManagerConfig(void);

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
    if ((ospi == NULL) || (config == NULL) ||
            ((instance != OCTOSPI1) && (instance != OCTOSPI2))) {
        return false;
    }

    ospi->Instance = instance;
    ospi->Init = *config;
    if (HAL_OSPI_Init(ospi) != HAL_OK) {
        return false;
    }

    QspiManagerConfig();
    return true;
}

static void QspiManagerConfig(void)
{
    const bool ospi1Enabled = (OCTOSPI1->CR & OCTOSPI_CR_EN) != 0U;
    const bool ospi2Enabled = (OCTOSPI2->CR & OCTOSPI_CR_EN) != 0U;

    CLEAR_BIT(OCTOSPI1->CR, OCTOSPI_CR_EN);
    CLEAR_BIT(OCTOSPI2->CR, OCTOSPI_CR_EN);

    /* The board uses two independent, non-multiplexed quad ports. Avoid
       HAL_OSPIM_Config(): it treats equal unused DQS/IOHigh ports as a
       conflict and disables the routing of the previously initialized OSPI. */
    MODIFY_REG(OCTOSPIM->CR,
               OCTOSPIM_CR_MUXEN | OCTOSPIM_CR_REQ2ACK_TIME, 0U);
    OCTOSPIM->PCR[0] = OCTOSPIM_PCR_CLKEN |
                       OCTOSPIM_PCR_NCSEN |
                       OCTOSPIM_PCR_IOLEN;
    OCTOSPIM->PCR[1] = OCTOSPIM_PCR_CLKEN |
                       OCTOSPIM_PCR_CLKSRC |
                       OCTOSPIM_PCR_NCSEN |
                       OCTOSPIM_PCR_NCSSRC |
                       OCTOSPIM_PCR_IOLEN |
                       OCTOSPIM_PCR_IOLSRC_1;

    if (ospi1Enabled) {
        SET_BIT(OCTOSPI1->CR, OCTOSPI_CR_EN);
    }
    if (ospi2Enabled) {
        SET_BIT(OCTOSPI2->CR, OCTOSPI_CR_EN);
    }
}
