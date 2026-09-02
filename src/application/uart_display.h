#ifndef UART_DISPLAY_H
#define UART_DISPLAY_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    UART_DISPLAY_ACTION_CONTINUE = 0,
    UART_DISPLAY_ACTION_STOP,
    UART_DISPLAY_ACTION_FATAL,
} UartDisplayAction_t;

typedef enum {
    UART_DISPLAY_ERROR_NONE = 0,
    UART_DISPLAY_ERROR_STATE = 1,
    UART_DISPLAY_ERROR_BAUD_RATE = 2,
    UART_DISPLAY_ERROR_DIMENSIONS = 3,
    UART_DISPLAY_ERROR_HEADER_FORMAT = 4,
    UART_DISPLAY_ERROR_HEADER_CRC = 5,
    UART_DISPLAY_ERROR_PAYLOAD_LENGTH = 6,
    UART_DISPLAY_ERROR_PAYLOAD_CRC = 7,
    UART_DISPLAY_ERROR_UART = 8,
    UART_DISPLAY_ERROR_LCD = 9,
    UART_DISPLAY_ERROR_INTERNAL = 10,
    UART_DISPLAY_ERROR_JPEG = 11,
} UartDisplayError_t;

void UartDisplayInit(void);
UartDisplayError_t UartDisplayOpen(uint16_t width, uint16_t height);
void UartDisplayClose(void);
bool UartDisplayIsActive(void);
bool UartDisplaySendReady(uint32_t baudRate);
bool UartDisplaySendNack(uint32_t sequence, UartDisplayError_t error);
void UartDisplayResetReception(void);
uint32_t UartDisplayGetCurrentSequence(void);
UartDisplayAction_t UartDisplayProcessData(const uint8_t *data, uint32_t size);

#endif
