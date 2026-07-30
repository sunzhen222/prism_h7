#include "qr_scanner.h"

#include <stdio.h>
#include <string.h>

#include "cmsis_os2.h"
#include "general_msg.h"
#include "quirc_internal.h"
#include "ui_msg.h"
#include "ui_msg_code.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_msg.h"

#define QR_SCANNER_IMAGE_BYTES       (QR_SCANNER_IMAGE_WIDTH * QR_SCANNER_IMAGE_HEIGHT)
#define QR_SCANNER_FLOOD_FILL_COUNT  (QR_SCANNER_IMAGE_HEIGHT * 2 / 3)

static bool QrScannerLock(uint32_t timeout);
static void QrScannerUnlock(void);
static void QrScannerConvertFrame(const uint16_t *frame, uint32_t frameWidth, uint8_t *image);
static void QrScannerBuildResult(const struct quirc_data *data, UiMsgQrResult_t *result);

static struct quirc g_qrDecoder __attribute__((section(".axi_ram.qr_decoder"), aligned(32)));
static struct quirc_flood_fill_vars g_qrFloodFill[QR_SCANNER_FLOOD_FILL_COUNT] __attribute__((section(".axi_ram.qr_flood_fill"), aligned(32)));
static struct quirc_code g_qrCode __attribute__((section(".d3_ram.qr_code"), aligned(32)));
static struct quirc_data g_qrData __attribute__((section(".d3_ram.qr_data"), aligned(32)));
static uint8_t *g_qrImage;
static osMutexId_t g_qrMutex;
static bool g_qrActive;
static bool g_qrFrameBusy;
static bool g_qrResultPending;
static uint32_t g_qrSession;
static uint32_t g_qrFrameSession;

void QrScannerInit(void)
{
    memset(&g_qrDecoder, 0, sizeof(g_qrDecoder));
    memset(g_qrFloodFill, 0, sizeof(g_qrFloodFill));
    memset(&g_qrCode, 0, sizeof(g_qrCode));
    memset(&g_qrData, 0, sizeof(g_qrData));

    g_qrImage = EXT_MALLOC(QR_SCANNER_IMAGE_BYTES);
    memset(g_qrImage, 0, QR_SCANNER_IMAGE_BYTES);

    g_qrDecoder.image = g_qrImage;
    g_qrDecoder.pixels = (quirc_pixel_t *)g_qrImage;
    g_qrDecoder.w = QR_SCANNER_IMAGE_WIDTH;
    g_qrDecoder.h = QR_SCANNER_IMAGE_HEIGHT;
    g_qrDecoder.num_flood_fill_vars = QR_SCANNER_FLOOD_FILL_COUNT;
    g_qrDecoder.flood_fill_vars = g_qrFloodFill;

    g_qrMutex = osMutexNew(NULL);
    ASSERT(g_qrMutex != NULL);
}

void QrScannerStart(void)
{
    bool locked;

    locked = QrScannerLock(osWaitForever);
    ASSERT(locked);
    g_qrSession++;
    g_qrActive = true;
    g_qrResultPending = false;
    QrScannerUnlock();
}

void QrScannerStop(void)
{
    bool locked;

    locked = QrScannerLock(osWaitForever);
    ASSERT(locked);
    g_qrSession++;
    g_qrActive = false;
    g_qrResultPending = false;
    QrScannerUnlock();
}

void QrScannerResume(void)
{
    bool locked;

    locked = QrScannerLock(osWaitForever);
    ASSERT(locked);
    if (g_qrActive) {
        g_qrResultPending = false;
    }
    QrScannerUnlock();
}

bool QrScannerSubmitFrame(const uint16_t *frame, uint32_t width, uint32_t height)
{
    uint8_t *image;
    uint32_t publishResult;
    int imageWidth;
    int imageHeight;
    bool available;
    bool locked;

    if ((frame == NULL) || (width < QR_SCANNER_IMAGE_X + QR_SCANNER_IMAGE_WIDTH) ||
            (height < QR_SCANNER_IMAGE_Y + QR_SCANNER_IMAGE_HEIGHT)) {
        return false;
    }

    locked = QrScannerLock(0);
    if (!locked) {
        return false;
    }
    available = g_qrActive && !g_qrFrameBusy && !g_qrResultPending;
    if (available) {
        g_qrFrameBusy = true;
        g_qrFrameSession = g_qrSession;
    }
    QrScannerUnlock();
    if (!available) {
        return false;
    }

    image = quirc_begin(&g_qrDecoder, &imageWidth, &imageHeight);
    if ((imageWidth != QR_SCANNER_IMAGE_WIDTH) || (imageHeight != QR_SCANNER_IMAGE_HEIGHT)) {
        locked = QrScannerLock(osWaitForever);
        ASSERT(locked);
        g_qrFrameBusy = false;
        QrScannerUnlock();
        return false;
    }
    QrScannerConvertFrame(frame, width, image);

    publishResult = PubValueMsg(BACKGROUND_MSG_QR_SCAN, 0);
    if (publishResult != MSG_SUCCESS) {
        locked = QrScannerLock(osWaitForever);
        ASSERT(locked);
        g_qrFrameBusy = false;
        QrScannerUnlock();
        return false;
    }
    return true;
}

void QrScannerProcess(void)
{
    UiMsgQrResult_t result;
    quirc_decode_error_t decodeError;
    uint32_t frameSession;
    int codeCount;
    bool activeFrame;
    bool decoded;
    bool locked;
    bool notifyUi;

    locked = QrScannerLock(osWaitForever);
    ASSERT(locked);
    frameSession = g_qrFrameSession;
    activeFrame = g_qrActive && g_qrFrameBusy && (frameSession == g_qrSession);
    QrScannerUnlock();

    decoded = false;
    if (activeFrame) {
        quirc_end(&g_qrDecoder);
        codeCount = quirc_count(&g_qrDecoder);
        for (int index = 0; index < codeCount; index++) {
            quirc_extract(&g_qrDecoder, index, &g_qrCode);
            decodeError = quirc_decode(&g_qrCode, &g_qrData);
            if (decodeError == QUIRC_ERROR_DATA_ECC) {
                quirc_flip(&g_qrCode);
                decodeError = quirc_decode(&g_qrCode, &g_qrData);
            }
            if (decodeError == QUIRC_SUCCESS) {
                QrScannerBuildResult(&g_qrData, &result);
                decoded = true;
                break;
            }
        }
    }

    locked = QrScannerLock(osWaitForever);
    ASSERT(locked);
    notifyUi = decoded && g_qrActive && (frameSession == g_qrSession);
    g_qrFrameBusy = false;
    if (notifyUi) {
        g_qrResultPending = true;
    }
    QrScannerUnlock();

    if (notifyUi) {
        printf("qr code detected, length=%lu\n", (unsigned long)result.length);
        SendUiMsg(UI_MSG_CODE_QR_RESULT, &result, sizeof(result));
    }
}

static bool QrScannerLock(uint32_t timeout)
{
    osStatus_t status;

    status = osMutexAcquire(g_qrMutex, timeout);
    return status == osOK;
}

static void QrScannerUnlock(void)
{
    osStatus_t status;

    status = osMutexRelease(g_qrMutex);
    ASSERT(status == osOK);
}

static void QrScannerConvertFrame(const uint16_t *frame, uint32_t frameWidth, uint8_t *image)
{
    for (uint32_t y = 0; y < QR_SCANNER_IMAGE_HEIGHT; y++) {
        const uint16_t *source = frame + (QR_SCANNER_IMAGE_Y + y) * frameWidth + QR_SCANNER_IMAGE_X;
        uint8_t *destination = image + y * QR_SCANNER_IMAGE_WIDTH;

        for (uint32_t x = 0; x < QR_SCANNER_IMAGE_WIDTH; x++) {
            uint16_t rawColor;
            uint16_t color;
            uint32_t red;
            uint32_t green;
            uint32_t blue;

            rawColor = source[x];
            color = (uint16_t)((rawColor << 8) | (rawColor >> 8));
            red = (color >> 11) & 0x1f;
            green = (color >> 5) & 0x3f;
            blue = color & 0x1f;
            destination[x] = (uint8_t)((red * 77 + green * 75 + blue * 29) >> 5);
        }
    }
}

static void QrScannerBuildResult(const struct quirc_data *data, UiMsgQrResult_t *result)
{
    uint32_t length;

    memset(result, 0, sizeof(*result));
    length = (uint32_t)data->payload_len;
    if (length > UI_MSG_QR_TEXT_MAX_LENGTH) {
        length = UI_MSG_QR_TEXT_MAX_LENGTH;
    }

    for (uint32_t index = 0; index < length; index++) {
        uint8_t value;

        value = data->payload[index];
        if ((value == 0) || ((value < 0x20) && (value != '\n') && (value != '\r') && (value != '\t'))) {
            result->text[index] = ' ';
        } else {
            result->text[index] = (char)value;
        }
    }
    result->text[length] = '\0';
    result->length = length;
}
