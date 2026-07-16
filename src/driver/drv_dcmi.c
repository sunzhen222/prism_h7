#include "drv_dcmi.h"

#include <stdio.h>

#include "cmsis_os2.h"
#include "main.h"
#include "user_assert.h"

#define DCMI_INPUT_WIDTH_PIXELS 640U
#define DCMI_BYTES_PER_PIXEL    2U
#define DCMI_CROP_X_PIXELS \
    ((DCMI_INPUT_WIDTH_PIXELS - DCMI_FRAME_WIDTH) / 2U)
#define DCMI_CROP_X_CLOCKS      (DCMI_CROP_X_PIXELS * DCMI_BYTES_PER_PIXEL)
#define DCMI_CROP_WIDTH_CLOCKS  (DCMI_FRAME_WIDTH * DCMI_BYTES_PER_PIXEL)
#define DCMI_FRAME_WORDS \
    (DCMI_FRAME_WIDTH * DCMI_FRAME_HEIGHT * DCMI_BYTES_PER_PIXEL / 4U)

DCMI_HandleTypeDef hdcmi;

static DMA_HandleTypeDef g_dcmiDma;
static osSemaphoreId_t g_dcmiFrameSemaphore;
static volatile bool g_dcmiCaptureSuccessful;
static volatile uint32_t g_dcmiFrameCount;
static volatile uint32_t g_dcmiErrorCount;
static volatile uint32_t g_dcmiLastError;

static bool DcmiWaitForFrameBlanking(uint32_t timeoutMs);

void HAL_DCMI_MspInit(DCMI_HandleTypeDef *dcmi)
{
    GPIO_InitTypeDef gpioInit = {0};

    if (dcmi->Instance != DCMI) {
        return;
    }

    __HAL_RCC_DCMI_CLK_ENABLE();
    __HAL_RCC_DMA2_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    gpioInit.Pin = GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_1;
    gpioInit.Mode = GPIO_MODE_AF_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpioInit.Alternate = GPIO_AF13_DCMI;
    HAL_GPIO_Init(GPIOE, &gpioInit);

    gpioInit.Pin = GPIO_PIN_4 | GPIO_PIN_6 | GPIO_PIN_10;
    HAL_GPIO_Init(GPIOA, &gpioInit);

    gpioInit.Pin = GPIO_PIN_13 | GPIO_PIN_7;
    HAL_GPIO_Init(GPIOB, &gpioInit);

    gpioInit.Pin = GPIO_PIN_6;
    HAL_GPIO_Init(GPIOC, &gpioInit);

    gpioInit.Pin = GPIO_PIN_3;
    HAL_GPIO_Init(GPIOD, &gpioInit);

    g_dcmiDma.Instance = DMA2_Stream0;
    g_dcmiDma.Init.Request = DMA_REQUEST_DCMI;
    g_dcmiDma.Init.Direction = DMA_PERIPH_TO_MEMORY;
    g_dcmiDma.Init.PeriphInc = DMA_PINC_DISABLE;
    g_dcmiDma.Init.MemInc = DMA_MINC_ENABLE;
    g_dcmiDma.Init.PeriphDataAlignment = DMA_PDATAALIGN_WORD;
    g_dcmiDma.Init.MemDataAlignment = DMA_MDATAALIGN_WORD;
    g_dcmiDma.Init.Mode = DMA_CIRCULAR;
    g_dcmiDma.Init.Priority = DMA_PRIORITY_VERY_HIGH;
    g_dcmiDma.Init.FIFOMode = DMA_FIFOMODE_ENABLE;
    g_dcmiDma.Init.FIFOThreshold = DMA_FIFO_THRESHOLD_FULL;
    g_dcmiDma.Init.MemBurst = DMA_MBURST_INC4;
    g_dcmiDma.Init.PeriphBurst = DMA_PBURST_SINGLE;
    ASSERT(HAL_DMA_Init(&g_dcmiDma) == HAL_OK);
    __HAL_LINKDMA(dcmi, DMA_Handle, g_dcmiDma);

    HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, 5U, 0U);
    HAL_NVIC_EnableIRQ(DMA2_Stream0_IRQn);
    HAL_NVIC_SetPriority(DCMI_IRQn, 5U, 0U);
    HAL_NVIC_EnableIRQ(DCMI_IRQn);
}

void DcmiInit(void)
{
    hdcmi.Instance = DCMI;
    hdcmi.Init.SynchroMode = DCMI_SYNCHRO_HARDWARE;
    hdcmi.Init.PCKPolarity = DCMI_PCKPOLARITY_RISING;
    hdcmi.Init.VSPolarity = DCMI_VSPOLARITY_HIGH;
    hdcmi.Init.HSPolarity = DCMI_HSPOLARITY_LOW;
    hdcmi.Init.CaptureRate = DCMI_CR_ALL_FRAME;
    hdcmi.Init.ExtendedDataMode = DCMI_EXTEND_DATA_8B;
    hdcmi.Init.JPEGMode = DCMI_JPEG_DISABLE;
    hdcmi.Init.ByteSelectMode = DCMI_BSM_ALL;
    hdcmi.Init.ByteSelectStart = DCMI_OEBS_ODD;
    hdcmi.Init.LineSelectMode = DCMI_LSM_ALL;
    hdcmi.Init.LineSelectStart = DCMI_OELS_ODD;
    ASSERT(HAL_DCMI_Init(&hdcmi) == HAL_OK);
    ASSERT(HAL_DCMI_ConfigCrop(&hdcmi, DCMI_CROP_X_CLOCKS, 0U,
                               DCMI_CROP_WIDTH_CLOCKS - 1U,
                               DCMI_FRAME_HEIGHT - 1U) == HAL_OK);
    ASSERT(HAL_DCMI_EnableCrop(&hdcmi) == HAL_OK);

    g_dcmiFrameSemaphore = osSemaphoreNew(1U, 0U, NULL);
    ASSERT(g_dcmiFrameSemaphore != NULL);
}

bool DcmiCaptureSnapshot(void *frameBuffer, uint32_t timeoutMs)
{
    osStatus_t waitStatus;

    if ((frameBuffer == NULL) || (((uintptr_t)frameBuffer & 3U) != 0U)) {
        return false;
    }

    while (osSemaphoreAcquire(g_dcmiFrameSemaphore, 0U) == osOK) {
    }
    g_dcmiCaptureSuccessful = false;
    g_dcmiLastError = HAL_DCMI_ERROR_NONE;

    if (!DcmiWaitForFrameBlanking(timeoutMs)) {
        g_dcmiLastError = HAL_DCMI_ERROR_TIMEOUT;
        g_dcmiErrorCount++;
        return false;
    }

    if (HAL_DCMI_Start_DMA(&hdcmi, DCMI_MODE_SNAPSHOT,
                           (uint32_t)frameBuffer, DCMI_FRAME_WORDS) != HAL_OK) {
        g_dcmiLastError = HAL_DCMI_GetError(&hdcmi);
        g_dcmiErrorCount++;
        return false;
    }

    waitStatus = osSemaphoreAcquire(g_dcmiFrameSemaphore, timeoutMs);
    if (waitStatus != osOK) {
        printf("camera: dcmi timeout cr=0x%08lx sr=0x%08lx risr=0x%08lx misr=0x%08lx ndtr=%lu dma=0x%08lx\n",
               (unsigned long)hdcmi.Instance->CR,
               (unsigned long)hdcmi.Instance->SR,
               (unsigned long)hdcmi.Instance->RISR,
               (unsigned long)hdcmi.Instance->MISR,
               (unsigned long)((DMA_Stream_TypeDef *)g_dcmiDma.Instance)->NDTR,
               (unsigned long)HAL_DMA_GetError(&g_dcmiDma));
        (void)HAL_DCMI_Stop(&hdcmi);
        g_dcmiLastError = HAL_DCMI_ERROR_TIMEOUT;
        g_dcmiErrorCount++;
        return false;
    }
    (void)HAL_DCMI_Stop(&hdcmi);
    return g_dcmiCaptureSuccessful;
}

static bool DcmiWaitForFrameBlanking(uint32_t timeoutMs)
{
    uint32_t startTime = HAL_GetTick();

    /* Synchronize just after the active-high vertical blanking pulse. */
    while (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7) == GPIO_PIN_RESET) {
        if ((HAL_GetTick() - startTime) >= timeoutMs) {
            return false;
        }
    }
    while (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7) == GPIO_PIN_SET) {
        if ((HAL_GetTick() - startTime) >= timeoutMs) {
            return false;
        }
    }
    return true;
}

uint32_t DcmiGetFrameCount(void)
{
    return g_dcmiFrameCount;
}

uint32_t DcmiGetErrorCount(void)
{
    return g_dcmiErrorCount;
}

uint32_t DcmiGetLastError(void)
{
    return g_dcmiLastError;
}

void DcmiDmaIrqHandler(void)
{
    HAL_DMA_IRQHandler(&g_dcmiDma);
}

void DcmiIrqHandler(void)
{
    HAL_DCMI_IRQHandler(&hdcmi);
}

void HAL_DCMI_FrameEventCallback(DCMI_HandleTypeDef *dcmi)
{
    if (dcmi->Instance == DCMI) {
        g_dcmiFrameCount++;
        g_dcmiCaptureSuccessful = true;
        (void)osSemaphoreRelease(g_dcmiFrameSemaphore);
    }
}

void HAL_DCMI_ErrorCallback(DCMI_HandleTypeDef *dcmi)
{
    if (dcmi->Instance == DCMI) {
        g_dcmiLastError = HAL_DCMI_GetError(dcmi);
        g_dcmiErrorCount++;
        g_dcmiCaptureSuccessful = false;
        (void)osSemaphoreRelease(g_dcmiFrameSemaphore);
    }
}
