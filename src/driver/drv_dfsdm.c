#include "drv_dfsdm.h"

#include "cmsis_os2.h"
#include "stm32h7xx_hal.h"
#include "user_assert.h"

#define DFSDM_TARGET_CLOCK_FREQ 2400000
#define DFSDM_OVERSAMPLING      50
#define DFSDM_ERROR_ARGUMENT    1
#define DFSDM_ERROR_START       2
#define DFSDM_ERROR_TIMEOUT     3
#define DFSDM_ERROR_STOP        4
#define DFSDM_ERROR_DMA         5
#define DFSDM_ERROR_BUSY        6

DFSDM_Channel_HandleTypeDef hdfsdm1_channel2;

static DFSDM_Filter_HandleTypeDef g_dfsdmFilter0;
static DMA_HandleTypeDef g_dfsdmDma;
static osSemaphoreId_t g_dfsdmSemaphore;
static osMutexId_t g_dfsdmMutex;
static volatile bool g_dfsdmError;
static volatile bool g_dfsdmStreamMode;
static volatile uint32_t g_dfsdmReadyHalf;
static uint32_t g_dfsdmClockFreq;
static uint32_t g_dfsdmLastError;
static int16_t *g_dfsdmStreamBuffer;
static uint32_t g_dfsdmStreamHalfSamples;

static void DfsdmDrainSemaphore(void);
static void DfsdmCleanInvalidateDmaBuffer(int16_t *samples, uint32_t sampleCount);
static void DfsdmInvalidateDmaBuffer(int16_t *samples, uint32_t sampleCount);

void DfsdmInit(void)
{
    GPIO_InitTypeDef gpioInit = {0};
    RCC_PeriphCLKInitTypeDef clockInit = {0};
    uint32_t dfsdmClockSource;
    uint32_t clockDivider;

    dfsdmClockSource = HAL_RCC_GetPCLK1Freq();
    clockDivider = (dfsdmClockSource + (DFSDM_TARGET_CLOCK_FREQ / 2)) /
                   DFSDM_TARGET_CLOCK_FREQ;
    ASSERT((clockDivider >= 2) && (clockDivider <= 256));
    g_dfsdmClockFreq = dfsdmClockSource / clockDivider;

    hdfsdm1_channel2.Instance = DFSDM1_Channel2;
    hdfsdm1_channel2.Init.OutputClock.Activation = ENABLE;
    hdfsdm1_channel2.Init.OutputClock.Selection = DFSDM_CHANNEL_OUTPUT_CLOCK_SYSTEM;
    hdfsdm1_channel2.Init.OutputClock.Divider = clockDivider;
    hdfsdm1_channel2.Init.Input.Multiplexer = DFSDM_CHANNEL_EXTERNAL_INPUTS;
    hdfsdm1_channel2.Init.Input.DataPacking = DFSDM_CHANNEL_STANDARD_MODE;
    hdfsdm1_channel2.Init.Input.Pins = DFSDM_CHANNEL_SAME_CHANNEL_PINS;
    hdfsdm1_channel2.Init.SerialInterface.Type = DFSDM_CHANNEL_SPI_RISING;
    hdfsdm1_channel2.Init.SerialInterface.SpiClock = DFSDM_CHANNEL_SPI_CLOCK_INTERNAL;
    hdfsdm1_channel2.Init.Awd.FilterOrder = DFSDM_CHANNEL_FASTSINC_ORDER;
    hdfsdm1_channel2.Init.Awd.Oversampling = 1;
    hdfsdm1_channel2.Init.Offset = 0;
    hdfsdm1_channel2.Init.RightBitShift = 0x00;

    clockInit.PeriphClockSelection = RCC_PERIPHCLK_DFSDM1;
    clockInit.Dfsdm1ClockSelection = RCC_DFSDM1CLKSOURCE_D2PCLK1;
    ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);

    __HAL_RCC_DFSDM1_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpioInit.Pin = GPIO_PIN_5;
    gpioInit.Mode = GPIO_MODE_AF_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    gpioInit.Alternate = GPIO_AF3_DFSDM1;
    HAL_GPIO_Init(GPIOC, &gpioInit);

    gpioInit.Pin = GPIO_PIN_0;
    gpioInit.Alternate = GPIO_AF6_DFSDM1;
    HAL_GPIO_Init(GPIOB, &gpioInit);

    ASSERT(HAL_DFSDM_ChannelInit(&hdfsdm1_channel2) == HAL_OK);

    g_dfsdmFilter0.Instance = DFSDM1_Filter0;
    g_dfsdmFilter0.Init.RegularParam.Trigger = DFSDM_FILTER_SW_TRIGGER;
    g_dfsdmFilter0.Init.RegularParam.FastMode = ENABLE;
    g_dfsdmFilter0.Init.RegularParam.DmaMode = ENABLE;
    g_dfsdmFilter0.Init.InjectedParam.Trigger = DFSDM_FILTER_SW_TRIGGER;
    g_dfsdmFilter0.Init.InjectedParam.ScanMode = DISABLE;
    g_dfsdmFilter0.Init.InjectedParam.DmaMode = DISABLE;
    g_dfsdmFilter0.Init.InjectedParam.ExtTrigger = DFSDM_FILTER_EXT_TRIG_TIM1_TRGO;
    g_dfsdmFilter0.Init.InjectedParam.ExtTriggerEdge = DFSDM_FILTER_EXT_TRIG_RISING_EDGE;
    g_dfsdmFilter0.Init.FilterParam.SincOrder = DFSDM_FILTER_SINC4_ORDER;
    g_dfsdmFilter0.Init.FilterParam.Oversampling = DFSDM_OVERSAMPLING;
    g_dfsdmFilter0.Init.FilterParam.IntOversampling = 1;
    ASSERT(HAL_DFSDM_FilterInit(&g_dfsdmFilter0) == HAL_OK);
    ASSERT(HAL_DFSDM_FilterConfigRegChannel(&g_dfsdmFilter0, DFSDM_CHANNEL_2, DFSDM_CONTINUOUS_CONV_ON) == HAL_OK);

    g_dfsdmDma.Instance = DMA1_Stream1;
    g_dfsdmDma.Init.Request = DMA_REQUEST_DFSDM1_FLT0;
    g_dfsdmDma.Init.Direction = DMA_PERIPH_TO_MEMORY;
    g_dfsdmDma.Init.PeriphInc = DMA_PINC_DISABLE;
    g_dfsdmDma.Init.MemInc = DMA_MINC_ENABLE;
    g_dfsdmDma.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    g_dfsdmDma.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
    g_dfsdmDma.Init.Mode = DMA_CIRCULAR;
    g_dfsdmDma.Init.Priority = DMA_PRIORITY_HIGH;
    g_dfsdmDma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    ASSERT(HAL_DMA_Init(&g_dfsdmDma) == HAL_OK);
    __HAL_LINKDMA(&g_dfsdmFilter0, hdmaReg, g_dfsdmDma);

    HAL_NVIC_SetPriority(DMA1_Stream1_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream1_IRQn);

    g_dfsdmSemaphore = osSemaphoreNew(1, 0, NULL);
    ASSERT(g_dfsdmSemaphore != NULL);
    g_dfsdmMutex = osMutexNew(NULL);
    ASSERT(g_dfsdmMutex != NULL);
}

bool DfsdmCapture(int16_t *samples, uint32_t sampleCount, uint32_t timeoutMs)
{
    HAL_StatusTypeDef halStatus;
    osStatus_t mutexStatus;
    osStatus_t semaphoreStatus;

    if ((samples == NULL) || (sampleCount == 0) ||
            (((uintptr_t)samples & 31) != 0) ||
            (((sampleCount * sizeof(int16_t)) & 31) != 0)) {
        g_dfsdmLastError = DFSDM_ERROR_ARGUMENT;
        return false;
    }

    mutexStatus = osMutexAcquire(g_dfsdmMutex, 0);
    if (mutexStatus != osOK) {
        g_dfsdmLastError = DFSDM_ERROR_BUSY;
        return false;
    }

    /* A single capture must stop writing after one complete buffer. */
    g_dfsdmDma.Init.Mode = DMA_NORMAL;
    halStatus = HAL_DMA_Init(&g_dfsdmDma);
    if (halStatus != HAL_OK) {
        g_dfsdmLastError = DFSDM_ERROR_START;
        g_dfsdmDma.Init.Mode = DMA_CIRCULAR;
        HAL_DMA_Init(&g_dfsdmDma);
        osMutexRelease(g_dfsdmMutex);
        return false;
    }

    DfsdmDrainSemaphore();
    g_dfsdmError = false;
    g_dfsdmStreamMode = false;
    g_dfsdmLastError = 0;
    DfsdmCleanInvalidateDmaBuffer(samples, sampleCount);
    halStatus = HAL_DFSDM_FilterRegularMsbStart_DMA(&g_dfsdmFilter0, samples, sampleCount);
    if (halStatus != HAL_OK) {
        g_dfsdmLastError = DFSDM_ERROR_START;
        g_dfsdmDma.Init.Mode = DMA_CIRCULAR;
        HAL_DMA_Init(&g_dfsdmDma);
        osMutexRelease(g_dfsdmMutex);
        return false;
    }

    semaphoreStatus = osSemaphoreAcquire(g_dfsdmSemaphore, timeoutMs);
    if (g_dfsdmDma.State == HAL_DMA_STATE_BUSY) {
        halStatus = HAL_DFSDM_FilterRegularStop_DMA(&g_dfsdmFilter0);
    } else {
        /* Normal DMA is already complete; aborting it would report an error. */
        halStatus = HAL_DFSDM_FilterRegularStop(&g_dfsdmFilter0);
    }
    DfsdmInvalidateDmaBuffer(samples, sampleCount);

    if (g_dfsdmError) {
        g_dfsdmLastError = DFSDM_ERROR_DMA;
    } else if (semaphoreStatus != osOK) {
        g_dfsdmLastError = DFSDM_ERROR_TIMEOUT;
    } else if (halStatus != HAL_OK) {
        g_dfsdmLastError = DFSDM_ERROR_STOP;
    }

    g_dfsdmDma.Init.Mode = DMA_CIRCULAR;
    halStatus = HAL_DMA_Init(&g_dfsdmDma);
    if (halStatus != HAL_OK) {
        g_dfsdmLastError = DFSDM_ERROR_STOP;
    }
    osMutexRelease(g_dfsdmMutex);
    return g_dfsdmLastError == 0;
}

bool DfsdmStartStream(int16_t *samples, uint32_t sampleCount)
{
    HAL_StatusTypeDef halStatus;
    osStatus_t mutexStatus;

    if ((samples == NULL) || (sampleCount == 0) || ((sampleCount & 31) != 0) || (((uintptr_t)samples & 31) != 0)) {
        g_dfsdmLastError = DFSDM_ERROR_ARGUMENT;
        return false;
    }

    mutexStatus = osMutexAcquire(g_dfsdmMutex, osWaitForever);
    if (mutexStatus != osOK) {
        g_dfsdmLastError = DFSDM_ERROR_BUSY;
        return false;
    }

    DfsdmDrainSemaphore();
    g_dfsdmError = false;
    g_dfsdmStreamMode = true;
    g_dfsdmReadyHalf = 0;
    g_dfsdmLastError = 0;
    g_dfsdmStreamBuffer = samples;
    g_dfsdmStreamHalfSamples = sampleCount / 2;
    DfsdmCleanInvalidateDmaBuffer(samples, sampleCount);
    halStatus = HAL_DFSDM_FilterRegularMsbStart_DMA(&g_dfsdmFilter0, samples, sampleCount);
    if (halStatus != HAL_OK) {
        g_dfsdmStreamMode = false;
        g_dfsdmLastError = DFSDM_ERROR_START;
        osMutexRelease(g_dfsdmMutex);
        return false;
    }

    return true;
}

bool DfsdmWaitStream(uint32_t timeoutMs, uint32_t *sampleOffset, uint32_t *sampleCount)
{
    osStatus_t semaphoreStatus;

    if ((sampleOffset == NULL) || (sampleCount == NULL) || !g_dfsdmStreamMode) {
        g_dfsdmLastError = DFSDM_ERROR_ARGUMENT;
        return false;
    }

    semaphoreStatus = osSemaphoreAcquire(g_dfsdmSemaphore, timeoutMs);
    if (g_dfsdmError) {
        g_dfsdmLastError = DFSDM_ERROR_DMA;
        return false;
    }
    if (semaphoreStatus != osOK) {
        g_dfsdmLastError = DFSDM_ERROR_TIMEOUT;
        return false;
    }

    *sampleOffset = g_dfsdmReadyHalf * g_dfsdmStreamHalfSamples;
    *sampleCount = g_dfsdmStreamHalfSamples;
    DfsdmInvalidateDmaBuffer(&g_dfsdmStreamBuffer[*sampleOffset], *sampleCount);
    return true;
}

bool DfsdmStopStream(void)
{
    HAL_StatusTypeDef halStatus;
    bool stopOk;

    if (!g_dfsdmStreamMode) {
        g_dfsdmLastError = DFSDM_ERROR_ARGUMENT;
        return false;
    }

    g_dfsdmStreamMode = false;
    halStatus = HAL_DFSDM_FilterRegularStop_DMA(&g_dfsdmFilter0);
    stopOk = halStatus == HAL_OK;
    if (!stopOk) {
        g_dfsdmLastError = DFSDM_ERROR_STOP;
    }
    osMutexRelease(g_dfsdmMutex);
    return stopOk;
}

uint32_t DfsdmGetClockFreq(void)
{
    return g_dfsdmClockFreq;
}

uint32_t DfsdmGetSampleRate(void)
{
    return g_dfsdmClockFreq / DFSDM_OVERSAMPLING;
}

uint32_t DfsdmGetLastError(void)
{
    return g_dfsdmLastError;
}

void DfsdmDmaIrqHandler(void)
{
    HAL_DMA_IRQHandler(&g_dfsdmDma);
}

void HAL_DFSDM_FilterRegConvHalfCpltCallback(DFSDM_Filter_HandleTypeDef *filter)
{
    osStatus_t semaphoreStatus;

    if ((filter->Instance == DFSDM1_Filter0) && g_dfsdmStreamMode) {
        g_dfsdmReadyHalf = 0;
        semaphoreStatus = osSemaphoreRelease(g_dfsdmSemaphore);
        if (semaphoreStatus != osOK) {
            g_dfsdmError = true;
        }
    }
}

void HAL_DFSDM_FilterRegConvCpltCallback(DFSDM_Filter_HandleTypeDef *filter)
{
    osStatus_t semaphoreStatus;

    if (filter->Instance == DFSDM1_Filter0) {
        if (g_dfsdmStreamMode) {
            g_dfsdmReadyHalf = 1;
        }
        semaphoreStatus = osSemaphoreRelease(g_dfsdmSemaphore);
        if (semaphoreStatus != osOK) {
            g_dfsdmError = true;
        }
    }
}

static void DfsdmDrainSemaphore(void)
{
    osStatus_t semaphoreStatus;

    semaphoreStatus = osSemaphoreAcquire(g_dfsdmSemaphore, 0);
    while (semaphoreStatus == osOK) {
        semaphoreStatus = osSemaphoreAcquire(g_dfsdmSemaphore, 0);
    }
}

static void DfsdmCleanInvalidateDmaBuffer(int16_t *samples, uint32_t sampleCount)
{
    if ((SCB->CCR & SCB_CCR_DC_Msk) == 0) {
        return;
    }

    SCB_CleanInvalidateDCache_by_Addr((uint32_t *)samples, sampleCount * sizeof(*samples));
}

static void DfsdmInvalidateDmaBuffer(int16_t *samples, uint32_t sampleCount)
{
    if ((SCB->CCR & SCB_CCR_DC_Msk) == 0) {
        return;
    }

    SCB_InvalidateDCache_by_Addr((uint32_t *)samples, sampleCount * sizeof(*samples));
}

void HAL_DFSDM_FilterErrorCallback(DFSDM_Filter_HandleTypeDef *filter)
{
    if (filter->Instance == DFSDM1_Filter0) {
        g_dfsdmError = true;
        osSemaphoreRelease(g_dfsdmSemaphore);
    }
}
