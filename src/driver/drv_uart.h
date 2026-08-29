#ifndef DRV_UART_H
#define DRV_UART_H

#include <stdbool.h>
#include <stdint.h>

#include "cmsis_os2.h"
#include "stm32h7xx_hal.h"

#define UART1_RX_THREAD_FLAG 0x00000001

extern UART_HandleTypeDef huart1;
extern UART_HandleTypeDef huart4;

void UartInit(void);
void UartStart(void);
void Uart1SetRxTask(osThreadId_t taskId);
bool Uart1StartRx(void);
void Uart1StopRx(void);
uint32_t Uart1Read(uint8_t *buffer, uint32_t bufferSize);
bool Uart1TakeRxError(void);
bool Uart1SetBaudRate(uint32_t baudRate);
uint32_t Uart1GetNormalBaudRate(void);
void Uart1SetLogEnabled(bool enabled);
bool Uart1TransmitAndDisableLogs(const uint8_t *data, uint32_t size);
bool Uart1DisplayTransmit(const uint8_t *data, uint32_t size, uint32_t timeout);
void Uart1DmaIrqHandler(void);

#endif
