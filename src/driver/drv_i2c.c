#include "drv_i2c.h"

#include "main.h"
#include "user_assert.h"

I2C_HandleTypeDef hi2c2;
I2C_HandleTypeDef hi2c4;

static void I2c2Init(void);
static void I2c4Init(void);

void HAL_I2C_MspInit(I2C_HandleTypeDef *i2c)
{
    GPIO_InitTypeDef gpioInit = {0};
    RCC_PeriphCLKInitTypeDef clockInit = {0};

    if (i2c->Instance == I2C2) {
        clockInit.PeriphClockSelection = RCC_PERIPHCLK_I2C2;
        clockInit.I2c123ClockSelection = RCC_I2C1235CLKSOURCE_D2PCLK1;
        ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);

        __HAL_RCC_GPIOB_CLK_ENABLE();
        gpioInit.Pin = GPIO_PIN_10 | GPIO_PIN_11;
        gpioInit.Mode = GPIO_MODE_AF_OD;
        gpioInit.Pull = GPIO_NOPULL;
        gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
        gpioInit.Alternate = GPIO_AF4_I2C2;
        HAL_GPIO_Init(GPIOB, &gpioInit);

        __HAL_RCC_I2C2_CLK_ENABLE();
    } else if (i2c->Instance == I2C4) {
        clockInit.PeriphClockSelection = RCC_PERIPHCLK_I2C4;
        clockInit.I2c4ClockSelection = RCC_I2C4CLKSOURCE_D3PCLK1;
        ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);

        __HAL_RCC_GPIOF_CLK_ENABLE();
        gpioInit.Pin = GPIO_PIN_14 | GPIO_PIN_15;
        gpioInit.Mode = GPIO_MODE_AF_OD;
        gpioInit.Pull = GPIO_NOPULL;
        gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
        gpioInit.Alternate = GPIO_AF4_I2C4;
        HAL_GPIO_Init(GPIOF, &gpioInit);

        __HAL_RCC_I2C4_CLK_ENABLE();
    }
}

void I2cInit(void)
{
    I2c2Init();
    I2c4Init();
}

static void I2c2Init(void)
{
    hi2c2.Instance = I2C2;
    hi2c2.Init.Timing = 0x10C0ECFF;
    hi2c2.Init.OwnAddress1 = 0;
    hi2c2.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    hi2c2.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c2.Init.OwnAddress2 = 0;
    hi2c2.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
    hi2c2.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    hi2c2.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
    ASSERT(HAL_I2C_Init(&hi2c2) == HAL_OK);
    ASSERT(HAL_I2CEx_ConfigAnalogFilter(&hi2c2,
                                        I2C_ANALOGFILTER_ENABLE) == HAL_OK);
    ASSERT(HAL_I2CEx_ConfigDigitalFilter(&hi2c2, 0) == HAL_OK);
}

static void I2c4Init(void)
{
    hi2c4.Instance = I2C4;
    hi2c4.Init.Timing = 0x10C0ECFF;
    hi2c4.Init.OwnAddress1 = 0;
    hi2c4.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    hi2c4.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c4.Init.OwnAddress2 = 0;
    hi2c4.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
    hi2c4.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    hi2c4.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
    ASSERT(HAL_I2C_Init(&hi2c4) == HAL_OK);
    ASSERT(HAL_I2CEx_ConfigAnalogFilter(&hi2c4,
                                        I2C_ANALOGFILTER_ENABLE) == HAL_OK);
    ASSERT(HAL_I2CEx_ConfigDigitalFilter(&hi2c4, 0) == HAL_OK);
}
