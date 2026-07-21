#include "drv_i2s.h"

#include "main.h"
#include "user_assert.h"

I2S_HandleTypeDef hi2s2;

void I2sInit(void)
{
    GPIO_InitTypeDef gpioInit = {0};
    RCC_PeriphCLKInitTypeDef clockInit = {0};

    hi2s2.Instance = SPI2;
    hi2s2.Init.Mode = I2S_MODE_MASTER_TX;
    hi2s2.Init.Standard = I2S_STANDARD_PHILIPS;
    hi2s2.Init.DataFormat = I2S_DATAFORMAT_16B;
    hi2s2.Init.MCLKOutput = I2S_MCLKOUTPUT_DISABLE;
    hi2s2.Init.AudioFreq = I2S_AUDIOFREQ_48K;
    hi2s2.Init.CPOL = I2S_CPOL_LOW;
    hi2s2.Init.FirstBit = I2S_FIRSTBIT_MSB;
    hi2s2.Init.WSInversion = I2S_WS_INVERSION_DISABLE;
    hi2s2.Init.Data24BitAlignment = I2S_DATA_24BIT_ALIGNMENT_RIGHT;
    hi2s2.Init.MasterKeepIOState = I2S_MASTER_KEEP_IO_STATE_DISABLE;

    clockInit.PeriphClockSelection = RCC_PERIPHCLK_SPI2;
    clockInit.PLL2.PLL2M = 1;
    clockInit.PLL2.PLL2N = 45;
    clockInit.PLL2.PLL2P = 2;
    clockInit.PLL2.PLL2Q = 2;
    clockInit.PLL2.PLL2R = 2;
    clockInit.PLL2.PLL2RGE = RCC_PLL2VCIRANGE_3;
    clockInit.PLL2.PLL2VCOSEL = RCC_PLL2VCOWIDE;
    clockInit.PLL2.PLL2FRACN = 0;
    clockInit.Spi123ClockSelection = RCC_SPI123CLKSOURCE_PLL2;
    ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);

    __HAL_RCC_SPI2_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    gpioInit.Pin = GPIO_PIN_1;
    gpioInit.Mode = GPIO_MODE_AF_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    gpioInit.Alternate = GPIO_AF5_SPI2;
    HAL_GPIO_Init(GPIOC, &gpioInit);

    gpioInit.Pin = GPIO_PIN_12;
    HAL_GPIO_Init(GPIOB, &gpioInit);

    gpioInit.Pin = GPIO_PIN_9;
    HAL_GPIO_Init(GPIOA, &gpioInit);

    ASSERT(HAL_I2S_Init(&hi2s2) == HAL_OK);
}

bool I2sSetAudioFreq(uint32_t audioFreq)
{
    HAL_StatusTypeDef status;

    if (hi2s2.Init.AudioFreq == audioFreq) {
        return true;
    }

    status = HAL_I2S_DeInit(&hi2s2);
    if (status != HAL_OK) {
        return false;
    }

    hi2s2.Init.AudioFreq = audioFreq;
    status = HAL_I2S_Init(&hi2s2);
    return status == HAL_OK;
}

bool I2sTransmit(const int16_t *samples, uint16_t sampleCount,
                 uint32_t timeout)
{
    HAL_StatusTypeDef status;

    status = HAL_I2S_Transmit(&hi2s2, (const uint16_t *)samples,
                              sampleCount, timeout);
    return status == HAL_OK;
}
