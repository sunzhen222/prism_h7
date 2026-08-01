#ifndef DRV_GPIO_H
#define DRV_GPIO_H

#include "stdint.h"
#include "stdbool.h"
#include "stm32h7xx_hal.h"

void GpioInit(void);
void SetGpioOutput(GPIO_TypeDef *gpio, uint16_t pin, GPIO_PinState pinState);
void SetGpioInput(GPIO_TypeDef *gpio, uint16_t pin, uint32_t pull);
void TurnLed(bool on);

#endif
