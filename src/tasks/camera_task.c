#include "camera_task.h"

#include <stdbool.h>
#include <stdio.h>

#include "cmsis_os2.h"
#include "drv_dcmi.h"
#include "drv_gc0308.h"
#include "drv_lcd.h"
#include "test_cmd.h"
#include "user_assert.h"
#include "user_memory.h"

#define CAMERA_CAPTURE_TIMEOUT_MS 1000U
#define CAMERA_LCD_TIMEOUT_MS     1000U
#define CAMERA_TEST_WARMUP_FRAMES 2U
#define CAMERA_LOG_PERIOD_FRAMES  100U
#define CAMERA_FRAME_PIXELS       (DCMI_FRAME_WIDTH * DCMI_FRAME_HEIGHT)
#define CAMERA_FRAME_BYTES        (CAMERA_FRAME_PIXELS * sizeof(uint16_t))


static void CameraTask(void *argument);
static void CameraLcdComplete(void *argument);
static void CameraSwapBytes(uint16_t *frameBuffer);

static osThreadId_t g_cameraTaskId;
static osSemaphoreId_t g_cameraLcdSemaphore;

void CreateCameraTask(void)
{
    const osThreadAttr_t cameraTaskAttributes = {
        .name = "CameraTask",
        .stack_size = 4096U,
        .priority = osPriorityHigh,
    };

    g_cameraLcdSemaphore = osSemaphoreNew(1U, 0U, NULL);
    ASSERT(g_cameraLcdSemaphore != NULL);
    g_cameraTaskId = osThreadNew(CameraTask, NULL, &cameraTaskAttributes);
    ASSERT(g_cameraTaskId != NULL);
}

/*
 * TODO: Optimize the live frame path later. PSRAM byte swapping costs about
 * 121 ms, while DCMI frame synchronization and snapshot capture cost about
 * 37 ms and 82 ms per frame.
 */
static void CameraTask(void *argument)
{
    uint16_t *frameBuffer;

    (void)argument;
    frameBuffer = EXT_MALLOC(CAMERA_FRAME_BYTES);

    printf("camera: initializing gc0308, mclk=24mhz\n");
    Gc0308Init();

    LcdClear(0U);
    while (1) {
        if (Gc0308Exist() == false) {
            osDelay(1000);
            break;
        }
        ASSERT(DcmiCaptureSnapshot(frameBuffer, CAMERA_CAPTURE_TIMEOUT_MS));
        CameraSwapBytes(frameBuffer);
        ASSERT(LcdDrawDma(0U, 0U, LCD_DISPLAY_WIDTH - 1U, LCD_DISPLAY_HEIGHT - 1U, frameBuffer, CameraLcdComplete, NULL));
        ASSERT(osSemaphoreAcquire(g_cameraLcdSemaphore, CAMERA_LCD_TIMEOUT_MS) == osOK);
    }
}

static void CameraLcdComplete(void *argument)
{
    (void)argument;
    (void)osSemaphoreRelease(g_cameraLcdSemaphore);
}

static void CameraSwapBytes(uint16_t *frameBuffer)
{
    for (uint32_t i = 0U; i < CAMERA_FRAME_PIXELS; i++) {
        uint16_t pixel = frameBuffer[i];

        frameBuffer[i] = (uint16_t)((pixel << 8U) | (pixel >> 8U));
    }
}

