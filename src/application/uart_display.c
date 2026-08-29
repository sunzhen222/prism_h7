#include "uart_display.h"

#include <string.h>

#include "camera.h"
#include "cmsis_os2.h"
#include "crc.h"
#include "drv_lcd.h"
#include "drv_uart.h"
#include "general_msg.h"
#include "stm32h7xx_hal.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_msg.h"

#define UART_DISPLAY_MAGIC                 0x50534455
#define UART_DISPLAY_VERSION               1
#define UART_DISPLAY_HEADER_SIZE           28
#define UART_DISPLAY_HEADER_CRC_SIZE       24
#define UART_DISPLAY_PAYLOAD_CRC_SIZE      4
#define UART_DISPLAY_MAX_PAYLOAD_SIZE      (320 * 480 * 2)
#define UART_DISPLAY_PIXEL_FORMAT_RGB565   1
#define UART_DISPLAY_TX_TIMEOUT_MS         1000
#define UART_DISPLAY_LCD_TIMEOUT_MS        1000

#define UART_DISPLAY_PACKET_FRAME_DATA     0x01
#define UART_DISPLAY_PACKET_STOP           0x02
#define UART_DISPLAY_PACKET_READY          0x80
#define UART_DISPLAY_PACKET_FRAME_ACK      0x81
#define UART_DISPLAY_PACKET_FRAME_NACK     0x82
#define UART_DISPLAY_PACKET_STOP_ACK       0x83

typedef enum {
    UART_DISPLAY_PARSE_MAGIC = 0,
    UART_DISPLAY_PARSE_HEADER,
    UART_DISPLAY_PARSE_PAYLOAD,
    UART_DISPLAY_PARSE_PAYLOAD_CRC,
} UartDisplayParseState_t;

typedef struct {
    UartDisplayParseState_t parseState;
    uint8_t header[UART_DISPLAY_HEADER_SIZE];
    uint8_t payloadCrcBytes[UART_DISPLAY_PAYLOAD_CRC_SIZE];
    uint32_t headerCount;
    uint32_t magicCount;
    uint32_t payloadCount;
    uint32_t payloadLength;
    uint32_t payloadCrc;
    uint32_t payloadCrcCount;
    uint32_t sequence;
    uint32_t arg0;
    uint32_t arg1;
    uint32_t receiveStartCycles;
    uint8_t packetType;
    bool responseFailed;
} UartDisplayParser_t;

typedef struct {
    volatile bool active;
    bool firstFrame;
    uint16_t width;
    uint16_t height;
    uint32_t framebufferSize;
    uint8_t *framebuffer;
    UartDisplayParser_t parser;
} UartDisplaySession_t;

static const uint8_t g_uartDisplayMagicBytes[4] = {0x55, 0x44, 0x53, 0x50};
static UartDisplaySession_t g_uartDisplaySession;
static osSemaphoreId_t g_uartDisplayLcdSemaphore;

static uint32_t UartDisplayGetU32(const uint8_t *data);
static void UartDisplayPutU32(uint8_t *data, uint32_t value);
static bool UartDisplaySendControl(uint8_t type, uint32_t sequence, uint32_t arg0, uint32_t arg1);
static void UartDisplayResetParser(void);
static void UartDisplayConsumeMagic(uint8_t byte);
static void UartDisplayResyncHeader(void);
static bool UartDisplayPreparePacket(void);
static UartDisplayAction_t UartDisplayFinishPacket(void);
static bool UartDisplayDrawFrame(void);
static void UartDisplayLcdComplete(void *argument);

void UartDisplayInit(void)
{
    g_uartDisplayLcdSemaphore = osSemaphoreNew(1, 0, NULL);
    ASSERT(g_uartDisplayLcdSemaphore != NULL);

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    UartDisplayResetParser();
}

UartDisplayError_t UartDisplayOpen(uint16_t width, uint16_t height)
{
    bool cameraWorking;
    bool ownerAcquired;
    bool lcdReady;
    bool byteSwapSet;

    if (g_uartDisplaySession.active || (width == 0) || (height == 0) || (width > LCD_DISPLAY_WIDTH) || (height > LCD_DISPLAY_HEIGHT)) {
        return UART_DISPLAY_ERROR_DIMENSIONS;
    }

    cameraWorking = CameraIsWorking();
    if (cameraWorking) {
        return UART_DISPLAY_ERROR_STATE;
    }
    ownerAcquired = LcdAcquireExternalOwner();
    if (!ownerAcquired) {
        return UART_DISPLAY_ERROR_STATE;
    }
    cameraWorking = CameraIsWorking();
    if (cameraWorking) {
        LcdReleaseExternalOwner();
        return UART_DISPLAY_ERROR_STATE;
    }

    lcdReady = LcdWaitDma(UART_DISPLAY_LCD_TIMEOUT_MS);
    if (!lcdReady) {
        LcdReleaseExternalOwner();
        return UART_DISPLAY_ERROR_LCD;
    }
    byteSwapSet = LcdSetDmaByteSwap(false);
    if (!byteSwapSet) {
        LcdReleaseExternalOwner();
        return UART_DISPLAY_ERROR_LCD;
    }

    g_uartDisplaySession.width = width;
    g_uartDisplaySession.height = height;
    g_uartDisplaySession.framebufferSize = (uint32_t)width * height * sizeof(uint16_t);
    g_uartDisplaySession.framebuffer = ExtMalloc(g_uartDisplaySession.framebufferSize);
    if (g_uartDisplaySession.framebuffer == NULL) {
        g_uartDisplaySession.framebufferSize = 0;
        LcdReleaseExternalOwner();
        return UART_DISPLAY_ERROR_INTERNAL;
    }
    UartDisplayResetParser();
    g_uartDisplaySession.firstFrame = true;
    g_uartDisplaySession.active = true;
    return UART_DISPLAY_ERROR_NONE;
}

void UartDisplayClose(void)
{
    bool lcdReady;
    bool lcdAborted;

    if (!g_uartDisplaySession.active && (g_uartDisplaySession.framebuffer == NULL)) {
        return;
    }

    lcdReady = LcdWaitDma(UART_DISPLAY_LCD_TIMEOUT_MS);
    if (!lcdReady) {
        lcdAborted = LcdAbortExternalDma();
        if (!lcdAborted) {
            return;
        }
    }
    g_uartDisplaySession.active = false;
    if (g_uartDisplaySession.framebuffer != NULL) {
        ExtFree(g_uartDisplaySession.framebuffer);
        g_uartDisplaySession.framebuffer = NULL;
    }
    g_uartDisplaySession.framebufferSize = 0;
    UartDisplayResetParser();
    LcdReleaseExternalOwner();
    PubValueMsg(UI_MSG_REFRESH, 0);
}

bool UartDisplayIsActive(void)
{
    return g_uartDisplaySession.active;
}

bool UartDisplaySendReady(uint32_t baudRate)
{
    uint32_t dimensions;

    dimensions = g_uartDisplaySession.width | ((uint32_t)g_uartDisplaySession.height << 16);
    return UartDisplaySendControl(UART_DISPLAY_PACKET_READY, 0, dimensions, baudRate);
}

bool UartDisplaySendNack(uint32_t sequence, UartDisplayError_t error)
{
    return UartDisplaySendControl(UART_DISPLAY_PACKET_FRAME_NACK, sequence, error, 0);
}

void UartDisplayResetReception(void)
{
    UartDisplayResetParser();
}

uint32_t UartDisplayGetCurrentSequence(void)
{
    return g_uartDisplaySession.parser.sequence;
}

UartDisplayAction_t UartDisplayProcessData(const uint8_t *data, uint32_t size)
{
    UartDisplayParser_t *parser = &g_uartDisplaySession.parser;
    UartDisplayAction_t action = UART_DISPLAY_ACTION_CONTINUE;
    uint32_t offset = 0;
    uint32_t copyCount;
    bool headerValid;

    if (!g_uartDisplaySession.active || (data == NULL)) {
        return UART_DISPLAY_ACTION_FATAL;
    }

    while ((offset < size) && (action == UART_DISPLAY_ACTION_CONTINUE)) {
        if (parser->parseState == UART_DISPLAY_PARSE_MAGIC) {
            UartDisplayConsumeMagic(data[offset]);
            offset++;
        } else if (parser->parseState == UART_DISPLAY_PARSE_HEADER) {
            copyCount = UART_DISPLAY_HEADER_SIZE - parser->headerCount;
            if (copyCount > (size - offset)) {
                copyCount = size - offset;
            }
            memcpy(parser->header + parser->headerCount, data + offset, copyCount);
            parser->headerCount += copyCount;
            offset += copyCount;
            if (parser->headerCount == UART_DISPLAY_HEADER_SIZE) {
                headerValid = UartDisplayPreparePacket();
                if (!headerValid) {
                    if (parser->responseFailed) {
                        return UART_DISPLAY_ACTION_FATAL;
                    }
                    UartDisplayResyncHeader();
                }
            }
        } else if (parser->parseState == UART_DISPLAY_PARSE_PAYLOAD) {
            copyCount = parser->payloadLength - parser->payloadCount;
            if (copyCount > (size - offset)) {
                copyCount = size - offset;
            }
            memcpy(g_uartDisplaySession.framebuffer + parser->payloadCount, data + offset, copyCount);
            parser->payloadCrc = crc32_ieee(parser->payloadCrc, data + offset, copyCount);
            parser->payloadCount += copyCount;
            offset += copyCount;
            if (parser->payloadCount == parser->payloadLength) {
                parser->parseState = UART_DISPLAY_PARSE_PAYLOAD_CRC;
            }
        } else {
            copyCount = UART_DISPLAY_PAYLOAD_CRC_SIZE - parser->payloadCrcCount;
            if (copyCount > (size - offset)) {
                copyCount = size - offset;
            }
            memcpy(parser->payloadCrcBytes + parser->payloadCrcCount, data + offset, copyCount);
            parser->payloadCrcCount += copyCount;
            offset += copyCount;
            if (parser->payloadCrcCount == UART_DISPLAY_PAYLOAD_CRC_SIZE) {
                action = UartDisplayFinishPacket();
                if (action == UART_DISPLAY_ACTION_CONTINUE) {
                    UartDisplayResetParser();
                }
            }
        }
    }
    return action;
}

static uint32_t UartDisplayGetU32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static void UartDisplayPutU32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
    data[2] = (uint8_t)(value >> 16);
    data[3] = (uint8_t)(value >> 24);
}

static bool UartDisplaySendControl(uint8_t type, uint32_t sequence, uint32_t arg0, uint32_t arg1)
{
    uint8_t packet[UART_DISPLAY_HEADER_SIZE + UART_DISPLAY_PAYLOAD_CRC_SIZE] = {0};
    uint32_t headerCrc;

    UartDisplayPutU32(packet, UART_DISPLAY_MAGIC);
    packet[4] = UART_DISPLAY_VERSION;
    packet[5] = type;
    UartDisplayPutU32(packet + 8, sequence);
    UartDisplayPutU32(packet + 16, arg0);
    UartDisplayPutU32(packet + 20, arg1);
    headerCrc = crc32_ieee(0, packet, UART_DISPLAY_HEADER_CRC_SIZE);
    UartDisplayPutU32(packet + 24, headerCrc);
    return Uart1DisplayTransmit(packet, sizeof(packet), UART_DISPLAY_TX_TIMEOUT_MS);
}

static void UartDisplayResetParser(void)
{
    UartDisplayParser_t *parser = &g_uartDisplaySession.parser;

    memset(parser, 0, sizeof(*parser));
    parser->parseState = UART_DISPLAY_PARSE_MAGIC;
}

static void UartDisplayConsumeMagic(uint8_t byte)
{
    UartDisplayParser_t *parser = &g_uartDisplaySession.parser;

    if (byte == g_uartDisplayMagicBytes[parser->magicCount]) {
        parser->header[parser->magicCount] = byte;
        parser->magicCount++;
        if (parser->magicCount == sizeof(g_uartDisplayMagicBytes)) {
            parser->headerCount = sizeof(g_uartDisplayMagicBytes);
            parser->parseState = UART_DISPLAY_PARSE_HEADER;
            parser->magicCount = 0;
        }
    } else {
        parser->magicCount = 0;
        if (byte == g_uartDisplayMagicBytes[0]) {
            parser->header[0] = byte;
            parser->magicCount = 1;
        }
    }
}

static void UartDisplayResyncHeader(void)
{
    UartDisplayParser_t *parser = &g_uartDisplaySession.parser;
    uint32_t start;
    uint32_t matchCount;
    uint32_t remaining;

    for (start = 1; start < UART_DISPLAY_HEADER_SIZE; start++) {
        remaining = UART_DISPLAY_HEADER_SIZE - start;
        matchCount = 0;
        while ((matchCount < remaining) && (matchCount < sizeof(g_uartDisplayMagicBytes)) && (parser->header[start + matchCount] == g_uartDisplayMagicBytes[matchCount])) {
            matchCount++;
        }
        if ((matchCount == sizeof(g_uartDisplayMagicBytes)) || ((matchCount == remaining) && (matchCount > 0))) {
            memmove(parser->header, parser->header + start, remaining);
            if (matchCount == sizeof(g_uartDisplayMagicBytes)) {
                parser->headerCount = remaining;
                parser->magicCount = 0;
                parser->parseState = UART_DISPLAY_PARSE_HEADER;
            } else {
                parser->headerCount = 0;
                parser->magicCount = matchCount;
                parser->parseState = UART_DISPLAY_PARSE_MAGIC;
            }
            return;
        }
    }
    UartDisplayResetParser();
}

static bool UartDisplayPreparePacket(void)
{
    UartDisplayParser_t *parser = &g_uartDisplaySession.parser;
    uint32_t receivedHeaderCrc;
    uint32_t calculatedHeaderCrc;
    uint32_t expectedDimensions;
    uint32_t expectedLength;
    uint16_t flags;
    bool responseSent;

    parser->sequence = UartDisplayGetU32(parser->header + 8);
    receivedHeaderCrc = UartDisplayGetU32(parser->header + 24);
    calculatedHeaderCrc = crc32_ieee(0, parser->header, UART_DISPLAY_HEADER_CRC_SIZE);
    if (receivedHeaderCrc != calculatedHeaderCrc) {
        responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_HEADER_CRC);
        parser->responseFailed = !responseSent;
        return false;
    }

    flags = (uint16_t)parser->header[6] | ((uint16_t)parser->header[7] << 8);
    if ((parser->header[4] != UART_DISPLAY_VERSION) || (flags != 0)) {
        responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_HEADER_FORMAT);
        parser->responseFailed = !responseSent;
        return false;
    }

    parser->packetType = parser->header[5];
    parser->payloadLength = UartDisplayGetU32(parser->header + 12);
    parser->arg0 = UartDisplayGetU32(parser->header + 16);
    parser->arg1 = UartDisplayGetU32(parser->header + 20);
    if (parser->packetType == UART_DISPLAY_PACKET_FRAME_DATA) {
        expectedDimensions = g_uartDisplaySession.width | ((uint32_t)g_uartDisplaySession.height << 16);
        expectedLength = g_uartDisplaySession.framebufferSize;
        if (parser->arg0 != expectedDimensions) {
            responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_DIMENSIONS);
            parser->responseFailed = !responseSent;
            return false;
        }
        if (parser->arg1 != UART_DISPLAY_PIXEL_FORMAT_RGB565) {
            responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_STATE);
            parser->responseFailed = !responseSent;
            return false;
        }
        if ((parser->payloadLength != expectedLength) || (parser->payloadLength > UART_DISPLAY_MAX_PAYLOAD_SIZE)) {
            responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_PAYLOAD_LENGTH);
            parser->responseFailed = !responseSent;
            return false;
        }
        parser->receiveStartCycles = DWT->CYCCNT;
        parser->parseState = UART_DISPLAY_PARSE_PAYLOAD;
    } else if (parser->packetType == UART_DISPLAY_PACKET_STOP) {
        if ((parser->payloadLength != 0) || (parser->arg0 != 0) || (parser->arg1 != 0)) {
            responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_PAYLOAD_LENGTH);
            parser->responseFailed = !responseSent;
            return false;
        }
        parser->parseState = UART_DISPLAY_PARSE_PAYLOAD_CRC;
    } else {
        responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_STATE);
        parser->responseFailed = !responseSent;
        return false;
    }
    return true;
}

static UartDisplayAction_t UartDisplayFinishPacket(void)
{
    UartDisplayParser_t *parser = &g_uartDisplaySession.parser;
    uint32_t receivedPayloadCrc;
    uint32_t receiveCycles;
    uint32_t receiveTimeUs;
    uint32_t cyclesPerUs;
    bool frameDrawn;
    bool responseSent;

    receivedPayloadCrc = UartDisplayGetU32(parser->payloadCrcBytes);
    if (receivedPayloadCrc != parser->payloadCrc) {
        responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_PAYLOAD_CRC);
        if (!responseSent) {
            return UART_DISPLAY_ACTION_FATAL;
        }
        return UART_DISPLAY_ACTION_CONTINUE;
    }

    if (parser->packetType == UART_DISPLAY_PACKET_STOP) {
        responseSent = UartDisplaySendControl(UART_DISPLAY_PACKET_STOP_ACK, parser->sequence, 0, 0);
        if (!responseSent) {
            return UART_DISPLAY_ACTION_FATAL;
        }
        return UART_DISPLAY_ACTION_STOP;
    }

    receiveCycles = DWT->CYCCNT - parser->receiveStartCycles;
    cyclesPerUs = SystemCoreClock / 1000000;
    if (cyclesPerUs == 0) {
        cyclesPerUs = 1;
    }
    receiveTimeUs = receiveCycles / cyclesPerUs;
    frameDrawn = UartDisplayDrawFrame();
    if (!frameDrawn) {
        responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_LCD);
        return UART_DISPLAY_ACTION_FATAL;
    }
    responseSent = UartDisplaySendControl(UART_DISPLAY_PACKET_FRAME_ACK, parser->sequence, receiveTimeUs, parser->payloadLength);
    if (!responseSent) {
        return UART_DISPLAY_ACTION_FATAL;
    }
    return UART_DISPLAY_ACTION_CONTINUE;
}

static bool UartDisplayDrawFrame(void)
{
    osStatus_t semaphoreStatus;
    bool drawStarted;

    semaphoreStatus = osSemaphoreAcquire(g_uartDisplayLcdSemaphore, 0);
    while (semaphoreStatus == osOK) {
        semaphoreStatus = osSemaphoreAcquire(g_uartDisplayLcdSemaphore, 0);
    }

    if (g_uartDisplaySession.firstFrame) {
        LcdClear(0);
        g_uartDisplaySession.firstFrame = false;
    }
    drawStarted = LcdDrawExternalDma(0, 0, g_uartDisplaySession.width - 1, g_uartDisplaySession.height - 1, g_uartDisplaySession.framebuffer, UartDisplayLcdComplete, g_uartDisplayLcdSemaphore);
    if (!drawStarted) {
        return false;
    }
    semaphoreStatus = osSemaphoreAcquire(g_uartDisplayLcdSemaphore, UART_DISPLAY_LCD_TIMEOUT_MS);
    return semaphoreStatus == osOK;
}

static void UartDisplayLcdComplete(void *argument)
{
    osSemaphoreRelease((osSemaphoreId_t)argument);
}
