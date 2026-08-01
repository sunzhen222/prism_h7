#include "drv_i2s.h"

#include "cmsis_os2.h"
#include "stm32h7xx_hal.h"
#include "user_assert.h"

I2S_HandleTypeDef hi2s2;

static DMA_HandleTypeDef g_i2sTxDma;
static osSemaphoreId_t g_i2sDmaSemaphore;
static volatile bool g_i2sDmaError;
static volatile uint32_t g_i2sDmaFreeHalf;

void I2sInit(void)
{
    GPIO_InitTypeDef gpioInit = {0};
    RCC_PeriphCLKInitTypeDef clockInit = {0};

    hi2s2.Instance = SPI2;
    hi2s2.Init.Mode = I2S_MODE_MASTER_TX;
    hi2s2.Init.Standard = I2S_STANDARD_PHILIPS;
    hi2s2.Init.DataFormat = I2S_DATAFORMAT_16B;
    hi2s2.Init.MCLKOutput = I2S_MCLKOUTPUT_DISABLE;
    hi2s2.Init.AudioFreq = I2S_AUDIOFREQ_48K;
    hi2s2.Init.CPOL = I2S_CPOL_LOW;
    hi2s2.Init.FirstBit = I2S_FIRSTBIT_MSB;
    hi2s2.Init.WSInversion = I2S_WS_INVERSION_DISABLE;
    hi2s2.Init.Data24BitAlignment = I2S_DATA_24BIT_ALIGNMENT_RIGHT;
    hi2s2.Init.MasterKeepIOState = I2S_MASTER_KEEP_IO_STATE_DISABLE;

    clockInit.PeriphClockSelection = RCC_PERIPHCLK_SPI2;
    clockInit.PLL2.PLL2M = 1;
    clockInit.PLL2.PLL2N = 45;
    clockInit.PLL2.PLL2P = 2;
    clockInit.PLL2.PLL2Q = 2;
    clockInit.PLL2.PLL2R = 2;
    clockInit.PLL2.PLL2RGE = RCC_PLL2VCIRANGE_3;
    clockInit.PLL2.PLL2VCOSEL = RCC_PLL2VCOWIDE;
    clockInit.PLL2.PLL2FRACN = 0;
    clockInit.Spi123ClockSelection = RCC_SPI123CLKSOURCE_PLL2;
    ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);

    __HAL_RCC_SPI2_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();
    __HAL_RCC_D2SRAM1_CLK_ENABLE();
    __HAL_RCC_D2SRAM2_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    gpioInit.Pin = GPIO_PIN_1;
    gpioInit.Mode = GPIO_MODE_AF_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    gpioInit.Alternate = GPIO_AF5_SPI2;
    HAL_GPIO_Init(GPIOC, &gpioInit);

    gpioInit.Pin = GPIO_PIN_12;
    HAL_GPIO_Init(GPIOB, &gpioInit);

    gpioInit.Pin = GPIO_PIN_9;
    HAL_GPIO_Init(GPIOA, &gpioInit);

    ASSERT(HAL_I2S_Init(&hi2s2) == HAL_OK);

    g_i2sTxDma.Instance = DMA1_Stream0;
    g_i2sTxDma.Init.Request = DMA_REQUEST_SPI2_TX;
    g_i2sTxDma.Init.Direction = DMA_MEMORY_TO_PERIPH;
    g_i2sTxDma.Init.PeriphInc = DMA_PINC_DISABLE;
    g_i2sTxDma.Init.MemInc = DMA_MINC_ENABLE;
    g_i2sTxDma.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    g_i2sTxDma.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
    g_i2sTxDma.Init.Mode = DMA_CIRCULAR;
    g_i2sTxDma.Init.Priority = DMA_PRIORITY_HIGH;
    g_i2sTxDma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    ASSERT(HAL_DMA_Init(&g_i2sTxDma) == HAL_OK);
    __HAL_LINKDMA(&hi2s2, hdmatx, g_i2sTxDma);

    HAL_NVIC_SetPriority(DMA1_Stream0_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream0_IRQn);

    g_i2sDmaSemaphore = osSemaphoreNew(1, 0, NULL);
    ASSERT(g_i2sDmaSemaphore != NULL);
}

bool I2sSetAudioFreq(uint32_t audioFreq)
{
    HAL_StatusTypeDef status;

    if (hi2s2.Init.AudioFreq == audioFreq) {
        return true;
    }

    status = HAL_I2S_DeInit(&hi2s2);
    if (status != HAL_OK) {
        return false;
    }

    hi2s2.Init.AudioFreq = audioFreq;
    status = HAL_I2S_Init(&hi2s2);
    return status == HAL_OK;
}

void I2sPrepareDmaBuffer(const int16_t *samples, uint16_t sampleCount)
{
    uint32_t byteCount;

    if ((SCB->CCR & SCB_CCR_DC_Msk) == 0) {
        return;
    }

    byteCount = (uint32_t)sampleCount * sizeof(*samples);
    byteCount = (byteCount + 31) & ~31;
    SCB_CleanDCache_by_Addr((uint32_t *)samples, (int32_t)byteCount);
}

bool I2sStartDma(const int16_t *samples, uint16_t sampleCount)
{
    osStatus_t semaphoreStatus;
    HAL_StatusTypeDef status;

    semaphoreStatus = osSemaphoreAcquire(g_i2sDmaSemaphore, 0);
    while (semaphoreStatus == osOK) {
        semaphoreStatus = osSemaphoreAcquire(g_i2sDmaSemaphore, 0);
    }

    g_i2sDmaError = false;
    g_i2sDmaFreeHalf = 0;
    I2sPrepareDmaBuffer(samples, sampleCount);
    status = HAL_I2S_Transmit_DMA(&hi2s2, (const uint16_t *)samples,
                                  sampleCount);
    return status == HAL_OK;
}

bool I2sPauseDma(void)
{
    HAL_StatusTypeDef status;

    status = HAL_I2S_DMAPause(&hi2s2);
    return status == HAL_OK;
}

bool I2sResumeDma(void)
{
    HAL_StatusTypeDef status;

    status = HAL_I2S_DMAResume(&hi2s2);
    return status == HAL_OK;
}

bool I2sWaitDma(uint32_t timeout, uint32_t *freeHalf)
{
    osStatus_t status;

    if (freeHalf == NULL) {
        return false;
    }

    status = osSemaphoreAcquire(g_i2sDmaSemaphore, timeout);
    if ((status != osOK) || g_i2sDmaError) {
        return false;
    }

    *freeHalf = g_i2sDmaFreeHalf;
    return true;
}

bool I2sStopDma(void)
{
    HAL_StatusTypeDef status;

    status = HAL_I2S_DMAStop(&hi2s2);
    return status == HAL_OK;
}

void I2sDmaIrqHandler(void)
{
    HAL_DMA_IRQHandler(&g_i2sTxDma);
}

void HAL_I2S_TxHalfCpltCallback(I2S_HandleTypeDef *i2s)
{
    if (i2s->Instance == SPI2) {
        g_i2sDmaFreeHalf = 0;
        osSemaphoreRelease(g_i2sDmaSemaphore);
    }
}

void HAL_I2S_TxCpltCallback(I2S_HandleTypeDef *i2s)
{
    if (i2s->Instance == SPI2) {
        g_i2sDmaFreeHalf = 1;
        osSemaphoreRelease(g_i2sDmaSemaphore);
    }
}

void HAL_I2S_ErrorCallback(I2S_HandleTypeDef *i2s)
{
    if (i2s->Instance == SPI2) {
        g_i2sDmaError = true;
        osSemaphoreRelease(g_i2sDmaSemaphore);
    }
}
