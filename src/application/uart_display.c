#include "uart_display.h"

#include <stdio.h>
#include <string.h>

#include "camera.h"
#include "cmsis_os2.h"
#include "crc.h"
#include "drv_lcd.h"
#include "drv_uart.h"
#include "general_msg.h"
#include "stm32h7xx_hal.h"
#include "tjpgd.h"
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
#define UART_DISPLAY_PIXEL_FORMAT_JPEG     2
#define UART_DISPLAY_JPEG_WORK_BUFFER_SIZE 4096
#define UART_DISPLAY_FRAME_ACK_PAYLOAD_SIZE 4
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
    const uint8_t *data;
    uint32_t size;
    uint32_t offset;
    uint16_t *pixels;
    uint16_t width;
    uint16_t height;
} UartDisplayJpegReader_t;

typedef struct {
    volatile bool active;
    bool firstFrame;
    uint16_t width;
    uint16_t height;
    uint32_t framebufferSize;
    uint8_t *framebuffer;
    uint8_t *jpegBuffer;
    uint32_t jpegBufferSize;
    UartDisplayParser_t parser;
} UartDisplaySession_t;

static const uint8_t g_uartDisplayMagicBytes[4] = {0x55, 0x44, 0x53, 0x50};
static UartDisplaySession_t g_uartDisplaySession;
static osSemaphoreId_t g_uartDisplayLcdSemaphore;
static JDEC g_uartDisplayJpegDecoder __attribute__((section(".axi_ram.uart_display_jpeg_decoder"), aligned(32)));
static uint8_t g_uartDisplayJpegWorkBuffer[UART_DISPLAY_JPEG_WORK_BUFFER_SIZE] __attribute__((section(".axi_ram.uart_display_jpeg_work"), aligned(32)));

static uint32_t UartDisplayGetU32(const uint8_t *data);
static void UartDisplayPutU32(uint8_t *data, uint32_t value);
static bool UartDisplaySendControl(uint8_t type, uint32_t sequence, uint32_t arg0, uint32_t arg1);
static bool UartDisplaySendFrameAck(uint32_t sequence, uint32_t receiveTimeUs, uint32_t payloadLength, uint32_t decodeTimeUs);
static void UartDisplayResetParser(void);
static void UartDisplayConsumeMagic(uint8_t byte);
static void UartDisplayResyncHeader(void);
static bool UartDisplayPreparePacket(void);
static UartDisplayAction_t UartDisplayFinishPacket(void);
static bool UartDisplayEnsureJpegResources(uint32_t payloadLength);
static bool UartDisplayDecodeJpeg(void);
static size_t UartDisplayJpegInput(JDEC *decoder, uint8_t *buffer, size_t size);
static int UartDisplayJpegOutput(JDEC *decoder, void *bitmap, JRECT *rectangle);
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
    if (g_uartDisplaySession.jpegBuffer != NULL) {
        ExtFree(g_uartDisplaySession.jpegBuffer);
        g_uartDisplaySession.jpegBuffer = NULL;
    }
    g_uartDisplaySession.jpegBufferSize = 0;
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
    uint8_t *payloadBuffer;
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
            payloadBuffer = parser->arg1 == UART_DISPLAY_PIXEL_FORMAT_JPEG ? g_uartDisplaySession.jpegBuffer : g_uartDisplaySession.framebuffer;
            memcpy(payloadBuffer + parser->payloadCount, data + offset, copyCount);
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

static bool UartDisplaySendFrameAck(uint32_t sequence, uint32_t receiveTimeUs, uint32_t payloadLength, uint32_t decodeTimeUs)
{
    uint8_t packet[UART_DISPLAY_HEADER_SIZE + UART_DISPLAY_FRAME_ACK_PAYLOAD_SIZE + UART_DISPLAY_PAYLOAD_CRC_SIZE] = {0};
    uint32_t headerCrc;
    uint32_t payloadCrc;

    UartDisplayPutU32(packet, UART_DISPLAY_MAGIC);
    packet[4] = UART_DISPLAY_VERSION;
    packet[5] = UART_DISPLAY_PACKET_FRAME_ACK;
    UartDisplayPutU32(packet + 8, sequence);
    UartDisplayPutU32(packet + 12, UART_DISPLAY_FRAME_ACK_PAYLOAD_SIZE);
    UartDisplayPutU32(packet + 16, receiveTimeUs);
    UartDisplayPutU32(packet + 20, payloadLength);
    headerCrc = crc32_ieee(0, packet, UART_DISPLAY_HEADER_CRC_SIZE);
    UartDisplayPutU32(packet + 24, headerCrc);
    UartDisplayPutU32(packet + UART_DISPLAY_HEADER_SIZE, decodeTimeUs);
    payloadCrc = crc32_ieee(0, packet + UART_DISPLAY_HEADER_SIZE, UART_DISPLAY_FRAME_ACK_PAYLOAD_SIZE);
    UartDisplayPutU32(packet + UART_DISPLAY_HEADER_SIZE + UART_DISPLAY_FRAME_ACK_PAYLOAD_SIZE, payloadCrc);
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
    bool jpegResourcesReady;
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
        if ((parser->arg1 != UART_DISPLAY_PIXEL_FORMAT_RGB565) && (parser->arg1 != UART_DISPLAY_PIXEL_FORMAT_JPEG)) {
            responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_STATE);
            parser->responseFailed = !responseSent;
            return false;
        }
        if (parser->arg1 == UART_DISPLAY_PIXEL_FORMAT_RGB565) {
            if (parser->payloadLength != expectedLength) {
                responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_PAYLOAD_LENGTH);
                parser->responseFailed = !responseSent;
                return false;
            }
        } else if ((parser->payloadLength == 0) || (parser->payloadLength > UART_DISPLAY_MAX_PAYLOAD_SIZE)) {
            responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_PAYLOAD_LENGTH);
            parser->responseFailed = !responseSent;
            return false;
        }
        if (parser->arg1 == UART_DISPLAY_PIXEL_FORMAT_JPEG) {
            jpegResourcesReady = UartDisplayEnsureJpegResources(parser->payloadLength);
            if (!jpegResourcesReady) {
                responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_INTERNAL);
                parser->responseFailed = !responseSent;
                return false;
            }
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
    uint32_t decodeStartCycles;
    uint32_t decodeTimeUs = 0;
    bool frameDrawn;
    bool frameDecoded;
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
    if (parser->arg1 == UART_DISPLAY_PIXEL_FORMAT_JPEG) {
        decodeStartCycles = DWT->CYCCNT;
        frameDecoded = UartDisplayDecodeJpeg();
        decodeTimeUs = (DWT->CYCCNT - decodeStartCycles) / cyclesPerUs;
        if (!frameDecoded) {
            responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_JPEG);
            if (!responseSent) {
                return UART_DISPLAY_ACTION_FATAL;
            }
            return UART_DISPLAY_ACTION_CONTINUE;
        }
    }
    frameDrawn = UartDisplayDrawFrame();
    if (!frameDrawn) {
        responseSent = UartDisplaySendNack(parser->sequence, UART_DISPLAY_ERROR_LCD);
        return UART_DISPLAY_ACTION_FATAL;
    }
    responseSent = UartDisplaySendFrameAck(parser->sequence, receiveTimeUs, parser->payloadLength, decodeTimeUs);
    if (!responseSent) {
        return UART_DISPLAY_ACTION_FATAL;
    }
    return UART_DISPLAY_ACTION_CONTINUE;
}

static bool UartDisplayEnsureJpegResources(uint32_t payloadLength)
{
    uint8_t *resizedBuffer;

    if ((g_uartDisplaySession.jpegBuffer != NULL) && (g_uartDisplaySession.jpegBufferSize >= payloadLength)) {
        return true;
    }

    if (g_uartDisplaySession.jpegBufferSize < payloadLength) {
        resizedBuffer = ExtRealloc(g_uartDisplaySession.jpegBuffer, payloadLength);
        if (resizedBuffer != NULL) {
            g_uartDisplaySession.jpegBuffer = resizedBuffer;
            g_uartDisplaySession.jpegBufferSize = payloadLength;
        }
    }
    if ((g_uartDisplaySession.jpegBuffer != NULL) && (g_uartDisplaySession.jpegBufferSize >= payloadLength)) {
        return true;
    }

    printf("uart display jpeg buffer allocation failed payload=%lu buffer=%p size=%lu\n", (unsigned long)payloadLength, (void *)g_uartDisplaySession.jpegBuffer, (unsigned long)g_uartDisplaySession.jpegBufferSize);
    PrintHeapInfo();
    return false;
}

static bool UartDisplayDecodeJpeg(void)
{
    UartDisplayParser_t *parser = &g_uartDisplaySession.parser;
    UartDisplayJpegReader_t reader = {0};
    JRESULT prepareResult;
    JRESULT decodeResult;

    reader.data = g_uartDisplaySession.jpegBuffer;
    reader.size = parser->payloadLength;
    reader.pixels = (uint16_t *)g_uartDisplaySession.framebuffer;
    reader.width = g_uartDisplaySession.width;
    reader.height = g_uartDisplaySession.height;
    prepareResult = jd_prepare(&g_uartDisplayJpegDecoder, UartDisplayJpegInput, g_uartDisplayJpegWorkBuffer, UART_DISPLAY_JPEG_WORK_BUFFER_SIZE, &reader);
    if (prepareResult != JDR_OK) {
        return false;
    }
    if ((g_uartDisplayJpegDecoder.width != reader.width) || (g_uartDisplayJpegDecoder.height != reader.height)) {
        return false;
    }
    decodeResult = jd_decomp(&g_uartDisplayJpegDecoder, UartDisplayJpegOutput, 0);
    return decodeResult == JDR_OK;
}

static size_t UartDisplayJpegInput(JDEC *decoder, uint8_t *buffer, size_t size)
{
    UartDisplayJpegReader_t *reader = decoder->device;
    size_t remaining;
    size_t readSize;

    remaining = reader->size - reader->offset;
    readSize = size < remaining ? size : remaining;
    if (buffer != NULL) {
        memcpy(buffer, reader->data + reader->offset, readSize);
    }
    reader->offset += readSize;
    return readSize;
}

static int UartDisplayJpegOutput(JDEC *decoder, void *bitmap, JRECT *rectangle)
{
    UartDisplayJpegReader_t *reader = decoder->device;
    const uint8_t *sourcePixels = bitmap;
    const uint8_t *sourceRow;
    uint16_t *destination;
    uint32_t rectangleWidth;

    if ((rectangle->right >= reader->width) || (rectangle->bottom >= reader->height)) {
        return 0;
    }

    rectangleWidth = (uint32_t)rectangle->right - rectangle->left + 1;
    for (uint32_t y = rectangle->top; y <= rectangle->bottom; y++) {
        sourceRow = sourcePixels + (y - rectangle->top) * rectangleWidth * 3;
        destination = reader->pixels + (uint32_t)y * reader->width + rectangle->left;
        for (uint32_t x = rectangle->left; x <= rectangle->right; x++) {
            uint8_t blue = *sourceRow++;
            uint8_t green = *sourceRow++;
            uint8_t red = *sourceRow++;

            *destination++ = (uint16_t)(((uint16_t)(red & 0xf8) << 8) | ((uint16_t)(green & 0xfc) << 3) | (blue >> 3));
        }
    }
    return 1;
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
