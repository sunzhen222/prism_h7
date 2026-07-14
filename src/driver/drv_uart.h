#ifndef DRV_UART_H
#define DRV_UART_H

#include "stm32h7xx_hal.h"

extern UART_HandleTypeDef huart1;
extern UART_HandleTypeDef huart4;

void UartInit(void);
void UartStart(void);

#endif
