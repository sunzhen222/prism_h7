#include "drv_gpio.h"

#include "battery.h"
#include "drv_touch.h"
#include "drv_button.h"
#include "stm32h7xx_hal.h"
#include "user_msg.h"

void GpioInit(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();

    GPIO_InitStruct.Pin = GPIO_PIN_3;
    GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);
    HAL_NVIC_SetPriority(EXTI3_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(EXTI3_IRQn);

    GPIO_InitStruct.Pin = GPIO_PIN_8;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF0_MCO;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    SetGpioOutput(GPIOF, GPIO_PIN_6, GPIO_PIN_RESET);
}

void SetGpioOutput(GPIO_TypeDef *gpio, uint16_t pin, GPIO_PinState pinState)
{
    GPIO_InitTypeDef gpioInit = {0};

    HAL_GPIO_WritePin(gpio, pin, pinState);
    gpioInit.Pin = pin;
    gpioInit.Mode = GPIO_MODE_OUTPUT_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(gpio, &gpioInit);
}

void SetGpioInput(GPIO_TypeDef *gpio, uint16_t pin, uint32_t pull)
{
    GPIO_InitTypeDef gpioInit = {0};

    gpioInit.Pin = pin;
    gpioInit.Mode = GPIO_MODE_INPUT;
    gpioInit.Pull = pull;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(gpio, &gpioInit);
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == GPIO_PIN_12) {
        TouchPadIntHandler();
    } else if (GPIO_Pin == GPIO_PIN_3) {
        PubValueMsg(BACKGROUND_MSG_LORA_IRQ, 0);
    } else if (GPIO_Pin == GPIO_PIN_5) {
        ButtonIntHandler();
    } else if (GPIO_Pin == GPIO_PIN_8) {
        PubValueMsg(BACKGROUND_MSG_REFRESH_BATTERY, 0);
    }
}

void TurnLed(bool on)
{
    if (on) {
        HAL_GPIO_WritePin(GPIOF, GPIO_PIN_6, GPIO_PIN_SET);
    } else {
        HAL_GPIO_WritePin(GPIOF, GPIO_PIN_6, GPIO_PIN_RESET);
    }
}
