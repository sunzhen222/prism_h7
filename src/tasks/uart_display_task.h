#ifndef UART_DISPLAY_TASK_H
#define UART_DISPLAY_TASK_H

#include <stdbool.h>

void CreateUartDisplayTask(void);
void UartDisplaySetEnabled(bool enabled);
bool UartDisplayIsEnabled(void);

#endif
