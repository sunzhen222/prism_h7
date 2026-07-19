#ifndef DRV_GPIO_H
#define DRV_GPIO_H

#include "main.h"

void GpioInit(void);
void SetGpioOutput(GPIO_TypeDef *gpio, uint16_t pin, GPIO_PinState pinState);
void SetGpioInput(GPIO_TypeDef *gpio, uint16_t pin, uint32_t pull);

#endif
