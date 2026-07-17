#include "camera_task.h"

#include <stdbool.h>
#include <stdio.h>

#include "cmsis_os2.h"
#include "drv_dcmi.h"
#include "drv_gc0308.h"
#include "drv_lcd.h"
#include "drv_psram.h"
#include "test_cmd.h"
#include "user_assert.h"

#define CAMERA_CAPTURE_TIMEOUT_MS 1000U
#define CAMERA_LCD_TIMEOUT_MS     1000U
#define CAMERA_TEST_WARMUP_FRAMES 2U
#define CAMERA_LOG_PERIOD_FRAMES  100U
#define CAMERA_FRAME_PIXELS       (DCMI_FRAME_WIDTH * DCMI_FRAME_HEIGHT)
#define CAMERA_FRAME_BUFFER       ((uint16_t *)PSRAM_BASE_ADDRESS)

_Static_assert(DCMI_FRAME_WIDTH == LCD_DISPLAY_WIDTH,
               "camera and lcd widths must match");
_Static_assert(DCMI_FRAME_HEIGHT == LCD_DISPLAY_HEIGHT,
               "camera and lcd heights must match");
_Static_assert(CAMERA_FRAME_PIXELS * sizeof(uint16_t) <= PSRAM_SIZE_BYTES,
               "camera frame buffer exceeds psram");

static void CameraTask(void *argument);
static void CameraLcdComplete(void *argument);
static void CameraSwapBytes(uint16_t *frameBuffer);
static bool CameraValidateTestFrame(const uint16_t *frameBuffer,
                                    uint32_t *checksum,
                                    uint32_t *transitionCount);
static bool CameraCaptureWarmupFrames(uint16_t *frameBuffer,
                                      uint32_t frameCount);
static void CameraStatusFunc(int argc, char *argv[]);

static osThreadId_t g_cameraTaskId;
static osSemaphoreId_t g_cameraLcdSemaphore;
static volatile bool g_cameraValidated;
static volatile uint32_t g_cameraDisplayedFrames;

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
    uint16_t *frameBuffer = CAMERA_FRAME_BUFFER;
    uint32_t checksum;
    uint32_t transitionCount;
    uint32_t logStartTime;

    (void)argument;
    RegisterTestCmd("camera status", CameraStatusFunc);

    printf("camera: initializing gc0308, mclk=24mhz\n");
    if (!Gc0308Init()) {
        printf("camera: gc0308 init failed, chip id=0x%02x\n",
               Gc0308GetChipId());
        osThreadExit();
    }
    printf("camera: gc0308 detected, chip id=0x%02x\n",
           Gc0308GetChipId());

    if (!Gc0308SetTestPattern(true)
            || !CameraCaptureWarmupFrames(frameBuffer,
                                          CAMERA_TEST_WARMUP_FRAMES)
            || !DcmiCaptureSnapshot(frameBuffer,
                                    CAMERA_CAPTURE_TIMEOUT_MS)) {
        printf("camera: test pattern capture failed, dcmi error=0x%08lx\n",
               (unsigned long)DcmiGetLastError());
        osThreadExit();
    }

    CameraSwapBytes(frameBuffer);
    if (!CameraValidateTestFrame(frameBuffer, &checksum, &transitionCount)) {
        printf("camera: frame validation failed, checksum=0x%08lx transitions=%lu\n",
               (unsigned long)checksum, (unsigned long)transitionCount);
        osThreadExit();
    }
    g_cameraValidated = true;
    printf("camera: driver validation passed, checksum=0x%08lx transitions=%lu\n",
           (unsigned long)checksum, (unsigned long)transitionCount);

    if (!Gc0308SetTestPattern(false)
            || !CameraCaptureWarmupFrames(frameBuffer,
                                          CAMERA_TEST_WARMUP_FRAMES)) {
        printf("camera: failed to switch to live image\n");
        osThreadExit();
    }

    LcdClear(0U);
    logStartTime = HAL_GetTick();
    for (;;) {
        uint32_t elapsedTime;

        if (!DcmiCaptureSnapshot(frameBuffer, CAMERA_CAPTURE_TIMEOUT_MS)) {
            printf("camera: capture failed, dcmi error=0x%08lx errors=%lu\n",
                   (unsigned long)DcmiGetLastError(),
                   (unsigned long)DcmiGetErrorCount());
            osDelay(100U);
            continue;
        }

        CameraSwapBytes(frameBuffer);
        while (osSemaphoreAcquire(g_cameraLcdSemaphore, 0U) == osOK) {
        }
        if (!LcdDrawDma(0U, 0U, LCD_DISPLAY_WIDTH - 1U,
                        LCD_DISPLAY_HEIGHT - 1U, frameBuffer,
                        CameraLcdComplete, NULL)
                || (osSemaphoreAcquire(g_cameraLcdSemaphore,
                                       CAMERA_LCD_TIMEOUT_MS) != osOK)) {
            printf("camera: lcd transfer failed\n");
            osDelay(100U);
            continue;
        }

        g_cameraDisplayedFrames++;
        if ((g_cameraDisplayedFrames % CAMERA_LOG_PERIOD_FRAMES) == 0U) {
            elapsedTime = HAL_GetTick() - logStartTime;
            printf("camera: live frames=%lu rate=%lu.%01lu fps dcmi errors=%lu\n",
                   (unsigned long)g_cameraDisplayedFrames,
                   (unsigned long)(CAMERA_LOG_PERIOD_FRAMES * 1000U
                                   / elapsedTime),
                   (unsigned long)(CAMERA_LOG_PERIOD_FRAMES * 10000U
                                   / elapsedTime % 10U),
                   (unsigned long)DcmiGetErrorCount());
            logStartTime = HAL_GetTick();
        }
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

static bool CameraValidateTestFrame(const uint16_t *frameBuffer,
                                    uint32_t *checksum,
                                    uint32_t *transitionCount)
{
    uint16_t previousPixel = frameBuffer[0];
    uint16_t minimumPixel = previousPixel;
    uint16_t maximumPixel = previousPixel;
    uint32_t hash = 2166136261UL;
    uint32_t transitions = 0U;
    uint32_t nonZeroPixels = 0U;

    for (uint32_t i = 0U; i < CAMERA_FRAME_PIXELS; i += 97U) {
        uint16_t pixel = frameBuffer[i];

        hash ^= pixel;
        hash *= 16777619UL;
        if (pixel < minimumPixel) {
            minimumPixel = pixel;
        }
        if (pixel > maximumPixel) {
            maximumPixel = pixel;
        }
        if (pixel != previousPixel) {
            transitions++;
        }
        if ((pixel != 0x0000U) && (pixel != 0xFFFFU)) {
            nonZeroPixels++;
        }
        previousPixel = pixel;
    }

    *checksum = hash;
    *transitionCount = transitions;
    return (minimumPixel != maximumPixel) && (transitions >= 4U)
           && (nonZeroPixels >= 16U);
}

static bool CameraCaptureWarmupFrames(uint16_t *frameBuffer,
                                      uint32_t frameCount)
{
    for (uint32_t i = 0U; i < frameCount; i++) {
        if (!DcmiCaptureSnapshot(frameBuffer, CAMERA_CAPTURE_TIMEOUT_MS)) {
            return false;
        }
    }
    return true;
}

static void CameraStatusFunc(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    printf("camera: chip id=0x%02x validated=%u captured=%lu displayed=%lu errors=%lu last=0x%08lx\n",
           Gc0308GetChipId(), g_cameraValidated ? 1U : 0U,
           (unsigned long)DcmiGetFrameCount(),
           (unsigned long)g_cameraDisplayedFrames,
           (unsigned long)DcmiGetErrorCount(),
           (unsigned long)DcmiGetLastError());
}
