#include "camera.h"
#include "drv_dcmi.h"
#include "drv_gc0308.h"
#include "drv_lcd.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_msg.h"
#include "stdio.h"
#include "drv_button.h"

#define CAMERA_CAPTURE_TIMEOUT_MS 1000U
#define CAMERA_LCD_TIMEOUT_MS     1000U
#define CAMERA_FRAME_PIXELS       (DCMI_FRAME_WIDTH * DCMI_FRAME_HEIGHT)
#define CAMERA_FRAME_BYTES        (CAMERA_FRAME_PIXELS * sizeof(uint16_t))

static bool g_cameraWorking = false;
static uint16_t *g_cameraFrameBuffer = NULL;
static uint32_t g_cameraFrameIndex = 0;
static osSemaphoreId_t g_cameraLcdSemaphore;

static void CameraLcdComplete(void *argument);
static void CameraButtonReleaseHandler(void);

void CameraInit(void)
{
    Gc0308Init();
    g_cameraLcdSemaphore = osSemaphoreNew(1U, 0U, NULL);
    ASSERT(g_cameraLcdSemaphore != NULL);
    RegisterButtonEvent(BUTTON_EVENT_RELEASE, CameraButtonReleaseHandler);
}

void StartCamera(void)
{
    g_cameraWorking = true;
    g_cameraFrameIndex = 0;
    LcdSetDmaByteSwap(true);
    PubValueMsg(UI_MSG_CAMERA_PROCESS, 0);
    if (g_cameraFrameBuffer != NULL) {
        EXT_FREE(g_cameraFrameBuffer);
    }
    g_cameraFrameBuffer = EXT_MALLOC(CAMERA_FRAME_BYTES);

    printf("Camera started\n");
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
    if (!g_cameraWorking) {
        return;
    }
    if (Gc0308Exist() == false) {
        return;
    }
    DcmiStartCapture(g_cameraFrameBuffer);
    WaitDcmiCaptureDone(CAMERA_CAPTURE_TIMEOUT_MS);
    ASSERT(LcdDrawDma(0, 0, LCD_DISPLAY_WIDTH - 1, LCD_DISPLAY_HEIGHT - 1, g_cameraFrameBuffer, CameraLcdComplete, NULL));
    ASSERT(osSemaphoreAcquire(g_cameraLcdSemaphore, CAMERA_LCD_TIMEOUT_MS) == osOK);
    g_cameraFrameIndex++;
    PubValueMsg(UI_MSG_CAMERA_PROCESS, 0);
}

bool CameraIsWorking(void)
{
    return g_cameraWorking;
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


