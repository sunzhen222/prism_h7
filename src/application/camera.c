#include "camera.h"
#include "gallery.h"
#include "drv_dcmi.h"
#include "drv_gc0308.h"
#include "drv_lcd.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_msg.h"
#include "stdio.h"
#include "drv_button.h"
#include "images_declare.h"
#include "qr_scanner.h"
#include "audio_task.h"
#include "sounds.h"
#include "touch_task.h"
#include "user_fs.h"

#define CAMERA_CAPTURE_TIMEOUT_MS       1000
#define CAMERA_LCD_TIMEOUT_MS           1000
#define CAMERA_FRAME_PIXELS             (DCMI_FRAME_WIDTH * DCMI_FRAME_HEIGHT)
#define CAMERA_FRAME_BYTES              (CAMERA_FRAME_PIXELS * sizeof(uint16_t))
#define CAMERA_SCANNER_GUIDE_LENGTH      36
#define CAMERA_SCANNER_GUIDE_THICKNESS   3
#define CAMERA_SCANNER_GUIDE_COLOR       0x07e0

static volatile bool g_cameraWorking = false;
static volatile bool g_cameraChecking;
static CameraMode_t g_cameraMode = CAMERA_MODE_PHOTO;
static uint16_t *g_cameraFrameBuffer = NULL;
static uint32_t g_cameraFrameIndex = 0;
static osSemaphoreId_t g_cameraLcdSemaphore;

static void CameraLcdComplete(void *argument);
static void CameraButtonReleaseHandler(void);
static uint16_t CameraByteSwap16(uint16_t value);
static uint16_t CameraScaleRgb565(uint16_t color, uint16_t brightnessPercent);
static uint16_t CameraBlendRgb565(uint16_t backgroundColor, uint16_t foregroundColor, uint8_t alpha);
static bool BackButtonPressed(void);
static bool SnapButtonPressed(void);
static bool CameraTakePhoto(void);
static void CameraDrawScannerGuide(void);
static void CameraFillRect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint16_t color);

void CameraInit(void)
{
    g_cameraLcdSemaphore = osSemaphoreNew(1, 0, NULL);
    ASSERT(g_cameraLcdSemaphore != NULL);
    RegisterButtonEvent(BUTTON_EVENT_RELEASE, CameraButtonReleaseHandler);
}

void StartCamera(CameraMode_t mode)
{
    bool lcdOwned;
    bool ready;
    int32_t lockState;

    lockState = osKernelLock();
    if (g_cameraChecking || g_cameraWorking) {
        osKernelRestoreLock(lockState);
        return;
    }
    g_cameraChecking = true;
    osKernelRestoreLock(lockState);
    lcdOwned = LcdIsExternalOwned();
    if (lcdOwned) {
        g_cameraChecking = false;
        printf("camera unavailable while uart display is active\n");
        return;
    }
    ready = Gc0308Init();
    if (!ready) {
        g_cameraChecking = false;
        printf("camera initialization failed\n");
        PubValueMsg(UI_MSG_HOME, 0);
        return;
    }
    g_cameraMode = mode;
    g_cameraWorking = true;
    g_cameraChecking = false;
    g_cameraFrameIndex = 0;
    LcdSetDmaByteSwap(true);
    PubValueMsg(UI_MSG_CAMERA_PROCESS, 0);
    if (g_cameraFrameBuffer != NULL) {
        EXT_FREE(g_cameraFrameBuffer);
    }
    g_cameraFrameBuffer = EXT_MALLOC(CAMERA_FRAME_BYTES);

    printf("camera started\n");
}

void StopCamera(void)
{
    g_cameraWorking = false;
    LcdSetDmaByteSwap(false);
    EXT_FREE(g_cameraFrameBuffer);
    g_cameraFrameBuffer = NULL;
}

void CameraProcess(void)
{
    bool backButtonPressed;
    bool captured;

    if (!g_cameraWorking) {
        return;
    }
    captured = DcmiCaptureFrame(g_cameraFrameBuffer, CAMERA_CAPTURE_TIMEOUT_MS);
    if (!captured) {
        printf("camera capture failed\n");
        StopCamera();
        PubValueMsg(UI_MSG_HOME, 0);
        return;
    }

    if (g_cameraMode == CAMERA_MODE_SCANNER) {
        QrScannerSubmitFrame(g_cameraFrameBuffer, DCMI_FRAME_WIDTH, DCMI_FRAME_HEIGHT);
        CameraDrawScannerGuide();
    } else {
        static bool snapButtonPressedLast = false;
        bool snapButtonPressed;

        snapButtonPressed = SnapButtonPressed();
        if (snapButtonPressed) {
            if (!snapButtonPressedLast) {
                printf("snap button pressed\n");
                CameraTakePhoto();
            }
            CameraDrawOsd(&img_camera_snap, 128, 380, 80);
        } else {
            CameraDrawOsd(&img_camera_snap, 128, 380, 100);
        }
        snapButtonPressedLast = snapButtonPressed;
    }

    backButtonPressed = BackButtonPressed();
    if (backButtonPressed) {
        CameraDrawOsd(&img_back, 16, 16, 70);
        PubValueMsg(UI_MSG_CAMERA_STOP, 0);
        PubValueMsg(UI_MSG_HOME, 0);
    } else {
        CameraDrawOsd(&img_back, 16, 16, 100);
    }

    ASSERT(LcdDrawDma(0, 0, LCD_DISPLAY_WIDTH - 1, LCD_DISPLAY_HEIGHT - 1, g_cameraFrameBuffer, CameraLcdComplete, NULL));
    ASSERT(osSemaphoreAcquire(g_cameraLcdSemaphore, CAMERA_LCD_TIMEOUT_MS) == osOK);
    g_cameraFrameIndex++;
    PubValueMsg(UI_MSG_CAMERA_PROCESS, 0);
}

bool CameraIsWorking(void)
{
    return g_cameraWorking;
}

void CameraDrawOsd(const lv_image_dsc_t *image, int16_t x, int16_t y, uint16_t brightnessPercent)
{
    const uint8_t *colorData;
    const uint8_t *alphaData = NULL;
    uint32_t colorDataSize;
    uint32_t requiredDataSize;
    uint32_t alphaStride = 0;
    int32_t sourceStartX;
    int32_t sourceStartY;
    int32_t sourceEndX;
    int32_t sourceEndY;

    if ((g_cameraFrameBuffer == NULL) || (image == NULL) || (image->data == NULL)) {
        return;
    }
    if (brightnessPercent > 100) {
        brightnessPercent = 100;
    }
    if ((image->header.cf != LV_COLOR_FORMAT_RGB565) && (image->header.cf != LV_COLOR_FORMAT_RGB565A8)) {
        return;
    }
    if ((image->header.w == 0) || (image->header.h == 0) || (image->header.stride < image->header.w * sizeof(uint16_t))) {
        return;
    }

    colorDataSize = image->header.stride * image->header.h;
    requiredDataSize = colorDataSize;
    colorData = image->data;
    if (image->header.cf == LV_COLOR_FORMAT_RGB565A8) {
        alphaStride = image->header.stride / sizeof(uint16_t);
        requiredDataSize += alphaStride * image->header.h;
        alphaData = colorData + colorDataSize;
    }
    if (image->data_size < requiredDataSize) {
        return;
    }

    sourceStartX = x < 0 ? -x : 0;
    sourceStartY = y < 0 ? -y : 0;
    sourceEndX = image->header.w;
    sourceEndY = image->header.h;
    if ((int32_t)x + sourceEndX > (int32_t)DCMI_FRAME_WIDTH) {
        sourceEndX = DCMI_FRAME_WIDTH - x;
    }
    if ((int32_t)y + sourceEndY > (int32_t)DCMI_FRAME_HEIGHT) {
        sourceEndY = DCMI_FRAME_HEIGHT - y;
    }
    if ((sourceStartX >= sourceEndX) || (sourceStartY >= sourceEndY)) {
        return;
    }

    for (int32_t sourceY = sourceStartY; sourceY < sourceEndY; sourceY++) {
        const uint8_t *sourceRow = colorData + sourceY * image->header.stride;
        const uint8_t *alphaRow = alphaData == NULL ? NULL : alphaData + sourceY * alphaStride;
        uint16_t *destinationRow = g_cameraFrameBuffer + (y + sourceY) * DCMI_FRAME_WIDTH;

        for (int32_t sourceX = sourceStartX; sourceX < sourceEndX; sourceX++) {
            uint32_t sourceOffset = sourceX * sizeof(uint16_t);
            uint16_t foregroundColor = sourceRow[sourceOffset] | ((uint16_t)sourceRow[sourceOffset + 1] << 8);
            uint8_t alpha = alphaRow == NULL ? LV_OPA_COVER : alphaRow[sourceX];
            uint16_t *destination = destinationRow + x + sourceX;

            if (alpha == LV_OPA_TRANSP) {
                continue;
            }
            foregroundColor = CameraScaleRgb565(foregroundColor, brightnessPercent);
            if (alpha == LV_OPA_COVER) {
                *destination = CameraByteSwap16(foregroundColor);
                continue;
            }

            uint16_t backgroundColor = CameraByteSwap16(*destination);
            uint16_t blendedColor = CameraBlendRgb565(backgroundColor, foregroundColor, alpha);
            *destination = CameraByteSwap16(blendedColor);
        }
    }
}

static void CameraLcdComplete(void *argument)
{
    (void)argument;
    osSemaphoreRelease(g_cameraLcdSemaphore);
}

static void CameraButtonReleaseHandler(void)
{
    if (g_cameraWorking) {
        PubValueMsg(UI_MSG_CAMERA_STOP, 0);
        PubValueMsg(UI_MSG_HOME, 0);
    }
}

static uint16_t CameraByteSwap16(uint16_t value)
{
    return (uint16_t)((value << 8) | (value >> 8));
}

static uint16_t CameraScaleRgb565(uint16_t color, uint16_t brightnessPercent)
{
    uint32_t red = ((color >> 11) & 0x1f) * brightnessPercent / 100;
    uint32_t green = ((color >> 5) & 0x3f) * brightnessPercent / 100;
    uint32_t blue = (color & 0x1f) * brightnessPercent / 100;

    return (uint16_t)((red << 11) | (green << 5) | blue);
}

static uint16_t CameraBlendRgb565(uint16_t backgroundColor, uint16_t foregroundColor, uint8_t alpha)
{
    uint32_t inverseAlpha = 255 - alpha;
    uint32_t red = ((((foregroundColor >> 11) & 0x1f) * alpha) + (((backgroundColor >> 11) & 0x1f) * inverseAlpha) + 127) / 255;
    uint32_t green = ((((foregroundColor >> 5) & 0x3f) * alpha) + (((backgroundColor >> 5) & 0x3f) * inverseAlpha) + 127) / 255;
    uint32_t blue = (((foregroundColor & 0x1f) * alpha) + ((backgroundColor & 0x1f) * inverseAlpha) + 127) / 255;

    return (uint16_t)((red << 11) | (green << 5) | blue);
}

static bool BackButtonPressed(void)
{
    TouchStatus_t *touchStatus = GetTouchStatus();
    if (!touchStatus->touch) {
        return false;
    }
    if (touchStatus->x <= 60 && touchStatus->y <= 60) {
        return true;
    }
    return false;
}

static bool SnapButtonPressed(void)
{
    TouchStatus_t *touchStatus = GetTouchStatus();
    if (!touchStatus->touch) {
        return false;
    }
    if ((touchStatus->x >= 128) && (touchStatus->x <= 128 + img_camera_snap.header.w) &&
            (touchStatus->y >= 380) && (touchStatus->y <= 380 + img_camera_snap.header.h)) {
        return true;
    }
    return false;
}

static bool CameraTakePhoto(void)
{
    GalleryPhoto_t photo;
    bool saved;
    bool soundQueued;
    bool soundsReady;
    bool storageReady;

    storageReady = FsMcuStorageReady();
    if (!storageReady) {
        printf("photo disabled while usb storage active\n");
        return false;
    }

    soundsReady = SoundsIsReady();
    if (soundsReady) {
        soundQueued = AudioTaskPlayFlashMaxVolume(SOUND_ADDRESS_SHUTTER_HARD, SOUND_SIZE_SHUTTER_HARD);
        if (!soundQueued) {
            printf("shutter sound queue failed\n");
        }
    }

    saved = GallerySaveRgb565(g_cameraFrameBuffer, DCMI_FRAME_WIDTH, DCMI_FRAME_HEIGHT, true, &photo);
    if (saved) {
        printf("photo saved: %s\n", photo.path);
    } else {
        printf("photo save failed\n");
    }
    return saved;
}

static void CameraDrawScannerGuide(void)
{
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t right;
    uint32_t bottom;

    x = QR_SCANNER_IMAGE_X + QR_SCANNER_GUIDE_MARGIN;
    y = QR_SCANNER_IMAGE_Y + QR_SCANNER_GUIDE_MARGIN;
    width = QR_SCANNER_IMAGE_WIDTH - QR_SCANNER_GUIDE_MARGIN * 2;
    height = QR_SCANNER_IMAGE_HEIGHT - QR_SCANNER_GUIDE_MARGIN * 2;
    right = x + width - CAMERA_SCANNER_GUIDE_THICKNESS;
    bottom = y + height - CAMERA_SCANNER_GUIDE_THICKNESS;

    CameraFillRect(x, y, CAMERA_SCANNER_GUIDE_LENGTH, CAMERA_SCANNER_GUIDE_THICKNESS, CAMERA_SCANNER_GUIDE_COLOR);
    CameraFillRect(x, y, CAMERA_SCANNER_GUIDE_THICKNESS, CAMERA_SCANNER_GUIDE_LENGTH, CAMERA_SCANNER_GUIDE_COLOR);
    CameraFillRect(right - CAMERA_SCANNER_GUIDE_LENGTH + CAMERA_SCANNER_GUIDE_THICKNESS, y, CAMERA_SCANNER_GUIDE_LENGTH, CAMERA_SCANNER_GUIDE_THICKNESS, CAMERA_SCANNER_GUIDE_COLOR);
    CameraFillRect(right, y, CAMERA_SCANNER_GUIDE_THICKNESS, CAMERA_SCANNER_GUIDE_LENGTH, CAMERA_SCANNER_GUIDE_COLOR);
    CameraFillRect(x, bottom, CAMERA_SCANNER_GUIDE_LENGTH, CAMERA_SCANNER_GUIDE_THICKNESS, CAMERA_SCANNER_GUIDE_COLOR);
    CameraFillRect(x, bottom - CAMERA_SCANNER_GUIDE_LENGTH + CAMERA_SCANNER_GUIDE_THICKNESS, CAMERA_SCANNER_GUIDE_THICKNESS, CAMERA_SCANNER_GUIDE_LENGTH, CAMERA_SCANNER_GUIDE_COLOR);
    CameraFillRect(right - CAMERA_SCANNER_GUIDE_LENGTH + CAMERA_SCANNER_GUIDE_THICKNESS, bottom, CAMERA_SCANNER_GUIDE_LENGTH, CAMERA_SCANNER_GUIDE_THICKNESS, CAMERA_SCANNER_GUIDE_COLOR);
    CameraFillRect(right, bottom - CAMERA_SCANNER_GUIDE_LENGTH + CAMERA_SCANNER_GUIDE_THICKNESS, CAMERA_SCANNER_GUIDE_THICKNESS, CAMERA_SCANNER_GUIDE_LENGTH, CAMERA_SCANNER_GUIDE_COLOR);
}

static void CameraFillRect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint16_t color)
{
    uint16_t frameColor;

    frameColor = CameraByteSwap16(color);
    for (uint32_t row = 0; row < height; row++) {
        uint16_t *destination;

        destination = g_cameraFrameBuffer + (y + row) * DCMI_FRAME_WIDTH + x;
        for (uint32_t column = 0; column < width; column++) {
            destination[column] = frameColor;
        }
    }
}

int32_t CameraCheckConnection(void)
{
    uint16_t *frame;
    bool ready;
    bool captured;
    int32_t result = -1;
    int32_t lockState = osKernelLock();
    if (g_cameraWorking || g_cameraChecking) {
        osKernelRestoreLock(lockState);
        return 2;
    }
    g_cameraChecking = true;
    osKernelRestoreLock(lockState);
    ready = Gc0308Init();
    if (!ready) {
        g_cameraChecking = false;
        return -1;
    }
    frame = ExtMalloc(CAMERA_FRAME_BYTES);
    if (frame == NULL) {
        g_cameraChecking = false;
        return 3;
    }
    captured = DcmiCaptureFrame(frame, 1000);
    if (!captured) {
        captured = DcmiCaptureFrame(frame, 1000);
    }
    if (captured) {
        for (uint32_t index = 1; index < CAMERA_FRAME_PIXELS; index++) {
            if (frame[index] != frame[0]) {
                result = 0;
                break;
            }
        }
        if (result != 0) {
            result = -2;
        }
    }
    ExtFree(frame);
    g_cameraChecking = false;
    return result;
}
