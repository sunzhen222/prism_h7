#include "drv_lcd.h"

#include <stdio.h>

#include "cmsis_os2.h"
#include "stm32h7xx_hal.h"
#include "test_cmd.h"
#include "user_assert.h"
#include "user_memory.h"

/*
 * The LCD D/CX pin is connected to FMC_A16. On a 16-bit FMC bus the CPU
 * address bit is shifted by one, so A16 is selected by address bit 17.
 */
#define LCD_FMC_BASE_ADDRESS 0x60000000UL
#define LCD_FMC_DATA_ADDRESS (LCD_FMC_BASE_ADDRESS + (1UL << 17))

#define LCD_COMMAND_REG (*(volatile uint16_t *)LCD_FMC_BASE_ADDRESS)
#define LCD_DATA_REG    (*(volatile uint16_t *)LCD_FMC_DATA_ADDRESS)

#define LCD_POWER_GPIO GPIOA
#define LCD_POWER_PIN  GPIO_PIN_5

#define LCD_BACKLIGHT_GPIO GPIOA
#define LCD_BACKLIGHT_PIN  GPIO_PIN_0

#define LCD_RESET_GPIO GPIOE
#define LCD_RESET_PIN  GPIO_PIN_15

#define LCD_PWM_FREQUENCY_HZ 1000U
#define LCD_PWM_PERIOD        1000U
#define LCD_DMA_BUFFER_LENGTH 128U
#define LCD_TEST_COLOR_COUNT  10U
#define LCD_TEST_CHUNK_ROWS   16U
#define LCD_TEST_CHUNK_PIXELS (LCD_DISPLAY_WIDTH * LCD_TEST_CHUNK_ROWS)
#define LCD_TEST_FRAME_PIXELS (LCD_DISPLAY_WIDTH * LCD_DISPLAY_HEIGHT)
#define LCD_TEST_FRAME_BYTES  (LCD_TEST_FRAME_PIXELS * sizeof(uint16_t))

static TIM_HandleTypeDef g_lcdBacklightTimer;
static MDMA_HandleTypeDef g_lcdDma;
static bool g_lcdBacklightInitialized;
static bool g_lcdIsOpen;
static volatile bool g_lcdExternalOwned;
static uint32_t g_lcdBrightness;
static LcdDrawCompleteCallback_t g_lcdDrawCompleteCallback;
static void *g_lcdDrawCompleteArgument;
static osSemaphoreId_t g_lcdTestDmaSemaphore;

static const uint16_t g_lcdTestColors[LCD_TEST_COLOR_COUNT] = {
    0x0000U, 0xFFFFU, 0xF800U, 0x07E0U, 0x001FU,
    0x07FFU, 0xF81FU, 0xFFE0U, 0x8410U, 0xFD20U,
};

static void LcdBacklightInit(void);
static void LcdSetBacklightDuty(uint32_t brightness);
static void LcdDmaInit(void);
static void LcdDmaComplete(MDMA_HandleTypeDef *dma);
static void LcdDmaError(MDMA_HandleTypeDef *dma);
static void LcdDmaFinish(void);
static bool LcdStartDma(uint16_t startX, uint16_t startY, uint16_t endX, uint16_t endY, const void *map, LcdDrawCompleteCallback_t completeCallback, void *argument);
static void LcdCleanDCache(const void *address, uint32_t size);
static void LcdTestFunc(int argc, char *argv[]);
static void LcdTestFillBuffer(uint16_t *buffer, uint32_t pixelCount,
                              uint16_t color);
static void LcdTestDrawScreen(const uint16_t *buffer, bool useDma);
static void LcdTestDrawFullScreen(const uint16_t *buffer, bool useDma);
static void LcdTestDmaComplete(void *argument);
static void LcdTestPrintResult(const char *name, uint32_t totalTimeMs);
static void LcdWriteCommand(uint8_t command);
static void LcdWriteParameter(uint8_t parameter);
static void LcdSetAddress(uint16_t startX, uint16_t startY, uint16_t endX,
                          uint16_t endY);
static void LcdConfig(void);

void LcdInit(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();

    HAL_GPIO_WritePin(LCD_POWER_GPIO, LCD_POWER_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LCD_RESET_GPIO, LCD_RESET_PIN, GPIO_PIN_RESET);

    GPIO_InitStruct.Pin = LCD_POWER_PIN;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LCD_POWER_GPIO, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = LCD_RESET_PIN;
    HAL_GPIO_Init(LCD_RESET_GPIO, &GPIO_InitStruct);

    LcdBacklightInit();
    LcdDmaInit();
    LcdOpen();
    LcdClear(0);
    SetLcdBackLight(100);

    g_lcdTestDmaSemaphore = osSemaphoreNew(1U, 0U, NULL);
    ASSERT(g_lcdTestDmaSemaphore != NULL);
    RegisterTestCmd("lcd test", LcdTestFunc);
}

void LcdOpen(void)
{
    if (g_lcdIsOpen) {
        return;
    }

    HAL_GPIO_WritePin(LCD_RESET_GPIO, LCD_RESET_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LCD_POWER_GPIO, LCD_POWER_PIN, GPIO_PIN_SET);
    HAL_Delay(10U);

    LcdReset();
    LcdConfig();
    g_lcdIsOpen = true;
    LcdSetBacklightDuty(g_lcdBrightness);
}

void LcdClose(bool powerOff)
{
    LcdSetBacklightDuty(0U);

    if (!g_lcdIsOpen) {
        return;
    }

    g_lcdIsOpen = false;
    while (HAL_MDMA_GetState(&g_lcdDma) == HAL_MDMA_STATE_BUSY) {
        osDelay(1);
    }
    LcdWriteCommand(0x28U);
    HAL_Delay(20U);
    LcdWriteCommand(0x10U);
    HAL_Delay(120U);

    HAL_GPIO_WritePin(LCD_RESET_GPIO, LCD_RESET_PIN, GPIO_PIN_RESET);
    if (powerOff) {
        HAL_GPIO_WritePin(LCD_POWER_GPIO, LCD_POWER_PIN, GPIO_PIN_RESET);
    }
}

bool LcdIsOpen(void)
{
    return g_lcdIsOpen;
}

void SetLcdBackLight(uint32_t brightness)
{
    if (brightness > 100U) {
        brightness = 100U;
    }

    g_lcdBrightness = brightness;
    if (g_lcdIsOpen) {
        LcdSetBacklightDuty(brightness);
    }
}

void LcdReset(void)
{
    HAL_GPIO_WritePin(LCD_RESET_GPIO, LCD_RESET_PIN, GPIO_PIN_RESET);
    HAL_Delay(100U);
    HAL_GPIO_WritePin(LCD_RESET_GPIO, LCD_RESET_PIN, GPIO_PIN_SET);
    HAL_Delay(200U);
}

void LcdDraw(uint16_t startX, uint16_t startY, uint16_t endX, uint16_t endY,
             const void *map)
{
    const uint16_t *pixels = (const uint16_t *)map;
    uint32_t pixelCount;

    if (pixels == NULL) {
        return;
    }

    pixelCount = ((uint32_t)endX - startX + 1U)
                 * ((uint32_t)endY - startY + 1U);
    LcdSetAddress(startX, startY, endX, endY);

    while (pixelCount > 0U) {
        LCD_DATA_REG = *pixels;
        pixels++;
        pixelCount--;
    }
}

bool LcdDrawDma(uint16_t startX, uint16_t startY, uint16_t endX,
                uint16_t endY, const void *map,
                LcdDrawCompleteCallback_t completeCallback, void *argument)
{
    if (g_lcdExternalOwned) {
        return false;
    }
    return LcdStartDma(startX, startY, endX, endY, map, completeCallback, argument);
}

bool LcdDrawExternalDma(uint16_t startX, uint16_t startY, uint16_t endX, uint16_t endY, const void *map, LcdDrawCompleteCallback_t completeCallback, void *argument)
{
    if (!g_lcdExternalOwned) {
        return false;
    }
    return LcdStartDma(startX, startY, endX, endY, map, completeCallback, argument);
}

bool LcdAcquireExternalOwner(void)
{
    if (g_lcdExternalOwned) {
        return false;
    }
    g_lcdExternalOwned = true;
    return true;
}

void LcdReleaseExternalOwner(void)
{
    g_lcdExternalOwned = false;
}

bool LcdIsExternalOwned(void)
{
    return g_lcdExternalOwned;
}

bool LcdWaitDma(uint32_t timeout)
{
    HAL_MDMA_StateTypeDef dmaState;
    uint32_t startTick = HAL_GetTick();
    uint32_t elapsed;

    dmaState = HAL_MDMA_GetState(&g_lcdDma);
    while (dmaState == HAL_MDMA_STATE_BUSY) {
        elapsed = HAL_GetTick() - startTick;
        if (elapsed >= timeout) {
            return false;
        }
        osDelay(1);
        dmaState = HAL_MDMA_GetState(&g_lcdDma);
    }
    return dmaState == HAL_MDMA_STATE_READY;
}

bool LcdAbortExternalDma(void)
{
    HAL_MDMA_StateTypeDef dmaState;
    HAL_StatusTypeDef abortStatus;
    HAL_StatusTypeDef deinitStatus;
    bool callbackPending;

    if (!g_lcdExternalOwned) {
        return false;
    }
    dmaState = HAL_MDMA_GetState(&g_lcdDma);
    if (dmaState == HAL_MDMA_STATE_READY) {
        return true;
    }
    callbackPending = g_lcdDrawCompleteCallback != NULL;
    if (dmaState == HAL_MDMA_STATE_BUSY) {
        abortStatus = HAL_MDMA_Abort(&g_lcdDma);
    } else {
        abortStatus = HAL_ERROR;
    }
    if (abortStatus != HAL_OK) {
        deinitStatus = HAL_MDMA_DeInit(&g_lcdDma);
        if (deinitStatus != HAL_OK) {
            return false;
        }
        LcdDmaInit();
    }
    if (callbackPending) {
        LcdDmaFinish();
    }
    dmaState = HAL_MDMA_GetState(&g_lcdDma);
    return dmaState == HAL_MDMA_STATE_READY;
}

static bool LcdStartDma(uint16_t startX, uint16_t startY, uint16_t endX, uint16_t endY, const void *map, LcdDrawCompleteCallback_t completeCallback, void *argument)
{
    HAL_MDMA_StateTypeDef dmaState;
    HAL_StatusTypeDef startStatus;
    uint32_t rowByteCount;
    uint32_t rowCount;
    uint32_t transferSize;

    dmaState = HAL_MDMA_GetState(&g_lcdDma);
    if ((map == NULL) || (completeCallback == NULL)
            || (dmaState != HAL_MDMA_STATE_READY)) {
        return false;
    }

    rowByteCount = ((uint32_t)endX - startX + 1U) * sizeof(uint16_t);
    rowCount = (uint32_t)endY - startY + 1U;
    transferSize = rowByteCount * rowCount;
    LcdCleanDCache(map, transferSize);

    g_lcdDrawCompleteCallback = completeCallback;
    g_lcdDrawCompleteArgument = argument;
    LcdSetAddress(startX, startY, endX, endY);

    startStatus = HAL_MDMA_Start_IT(&g_lcdDma, (uint32_t)map,
                                    LCD_FMC_DATA_ADDRESS, rowByteCount,
                                    rowCount);
    if (startStatus != HAL_OK) {
        g_lcdDrawCompleteCallback = NULL;
        g_lcdDrawCompleteArgument = NULL;
        return false;
    }

    return true;
}

bool LcdSetDmaByteSwap(bool enable)
{
    HAL_MDMA_StateTypeDef dmaState;
    bool dmaEnabled;
    uint32_t endianness;

    dmaState = HAL_MDMA_GetState(&g_lcdDma);
    if (dmaState != HAL_MDMA_STATE_READY) {
        return false;
    }

    dmaEnabled = (READ_BIT(g_lcdDma.Instance->CCR, MDMA_CCR_EN) != 0);
    if (dmaEnabled) {
        return false;
    }

    if (enable) {
        endianness = MDMA_LITTLE_BYTE_ENDIANNESS_EXCHANGE;
    } else {
        endianness = MDMA_LITTLE_ENDIANNESS_PRESERVE;
    }

    g_lcdDma.Init.Endianness = endianness;
    MODIFY_REG(g_lcdDma.Instance->CCR, MDMA_CCR_BEX, endianness);
    return true;
}

void LcdDmaIrqHandler(void)
{
    HAL_MDMA_IRQHandler(&g_lcdDma);
}

void LcdClear(uint16_t color)
{
    uint32_t pixelCount;

    LcdSetAddress(0U, 0U, LCD_DISPLAY_WIDTH - 1U, LCD_DISPLAY_HEIGHT - 1U);
    pixelCount = LCD_DISPLAY_WIDTH * LCD_DISPLAY_HEIGHT;
    while (pixelCount > 0U) {
        LCD_DATA_REG = (uint16_t)color;
        pixelCount--;
    }
}

static void LcdBacklightInit(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    RCC_ClkInitTypeDef ClockConfig = {0};
    TIM_OC_InitTypeDef OutputConfig = {0};
    uint32_t flashLatency;
    uint32_t timerClock;

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_TIM5_CLK_ENABLE();

    GPIO_InitStruct.Pin = LCD_BACKLIGHT_PIN;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    GPIO_InitStruct.Alternate = GPIO_AF2_TIM5;
    HAL_GPIO_Init(LCD_BACKLIGHT_GPIO, &GPIO_InitStruct);

    HAL_RCC_GetClockConfig(&ClockConfig, &flashLatency);
    timerClock = HAL_RCC_GetPCLK1Freq();
    if (ClockConfig.APB1CLKDivider != RCC_HCLK_DIV1) {
        timerClock *= 2U;
    }

    g_lcdBacklightTimer.Instance = TIM5;
    g_lcdBacklightTimer.Init.Prescaler =
        (timerClock / (LCD_PWM_FREQUENCY_HZ * LCD_PWM_PERIOD)) - 1U;
    g_lcdBacklightTimer.Init.CounterMode = TIM_COUNTERMODE_UP;
    g_lcdBacklightTimer.Init.Period = LCD_PWM_PERIOD - 1U;
    g_lcdBacklightTimer.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    g_lcdBacklightTimer.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    ASSERT(HAL_TIM_PWM_Init(&g_lcdBacklightTimer) == HAL_OK);

    OutputConfig.OCMode = TIM_OCMODE_PWM1;
    OutputConfig.Pulse = 0U;
    OutputConfig.OCPolarity = TIM_OCPOLARITY_HIGH;
    OutputConfig.OCFastMode = TIM_OCFAST_DISABLE;
    ASSERT(HAL_TIM_PWM_ConfigChannel(&g_lcdBacklightTimer, &OutputConfig,
                                     TIM_CHANNEL_1) == HAL_OK);
    ASSERT(HAL_TIM_PWM_Start(&g_lcdBacklightTimer, TIM_CHANNEL_1) == HAL_OK);

    g_lcdBacklightInitialized = true;
    LcdSetBacklightDuty(0U);
}

static void LcdSetBacklightDuty(uint32_t brightness)
{
    uint32_t pulse;

    if (!g_lcdBacklightInitialized) {
        return;
    }

    pulse = (brightness * LCD_PWM_PERIOD) / 100U;
    __HAL_TIM_SET_COMPARE(&g_lcdBacklightTimer, TIM_CHANNEL_1, pulse);
}

static void LcdDmaInit(void)
{
    __HAL_RCC_MDMA_CLK_ENABLE();

    g_lcdDma.Instance = MDMA_Channel0;
    g_lcdDma.Init.Request = MDMA_REQUEST_SW;
    g_lcdDma.Init.TransferTriggerMode = MDMA_FULL_TRANSFER;
    g_lcdDma.Init.Priority = MDMA_PRIORITY_HIGH;
    g_lcdDma.Init.Endianness = MDMA_LITTLE_ENDIANNESS_PRESERVE;
    g_lcdDma.Init.SourceInc = MDMA_SRC_INC_HALFWORD;
    g_lcdDma.Init.DestinationInc = MDMA_DEST_INC_DISABLE;
    g_lcdDma.Init.SourceDataSize = MDMA_SRC_DATASIZE_HALFWORD;
    g_lcdDma.Init.DestDataSize = MDMA_DEST_DATASIZE_HALFWORD;
    g_lcdDma.Init.DataAlignment = MDMA_DATAALIGN_RIGHT;
    g_lcdDma.Init.BufferTransferLength = LCD_DMA_BUFFER_LENGTH;
    g_lcdDma.Init.SourceBurst = MDMA_SOURCE_BURST_16BEATS;
    g_lcdDma.Init.DestBurst = MDMA_DEST_BURST_SINGLE;
    g_lcdDma.Init.SourceBlockAddressOffset = 0;
    g_lcdDma.Init.DestBlockAddressOffset = 0;
    ASSERT(HAL_MDMA_Init(&g_lcdDma) == HAL_OK);

    g_lcdDma.XferCpltCallback = LcdDmaComplete;
    g_lcdDma.XferErrorCallback = LcdDmaError;

    HAL_NVIC_SetPriority(MDMA_IRQn, 5U, 0U);
    HAL_NVIC_EnableIRQ(MDMA_IRQn);
}

static void LcdDmaComplete(MDMA_HandleTypeDef *dma)
{
    (void)dma;
    LcdDmaFinish();
}

static void LcdDmaError(MDMA_HandleTypeDef *dma)
{
    (void)dma;
    LcdDmaFinish();
}

static void LcdDmaFinish(void)
{
    LcdDrawCompleteCallback_t completeCallback =
        g_lcdDrawCompleteCallback;
    void *argument = g_lcdDrawCompleteArgument;

    g_lcdDrawCompleteCallback = NULL;
    g_lcdDrawCompleteArgument = NULL;
    if (completeCallback != NULL) {
        completeCallback(argument);
    }
}

static void LcdCleanDCache(const void *address, uint32_t size)
{
    uintptr_t startAddress;
    uintptr_t endAddress;

    if ((SCB->CCR & SCB_CCR_DC_Msk) == 0U) {
        return;
    }

    startAddress = (uintptr_t)address & ~(uintptr_t)31U;
    endAddress = ((uintptr_t)address + size + 31U) & ~(uintptr_t)31U;
    SCB_CleanDCache_by_Addr((uint32_t *)startAddress,
                            (int32_t)(endAddress - startAddress));
}

static void LcdTestFunc(int argc, char *argv[])
{
    uint16_t *buffer;
    uint16_t *psramBuffer;
    uint32_t startTime;
    uint32_t totalTime;

    (void)argc;
    (void)argv;

    buffer = SRAM_MALLOC(LCD_TEST_CHUNK_PIXELS * sizeof(uint16_t));
    psramBuffer = EXT_MALLOC(LCD_TEST_FRAME_BYTES);
    while (HAL_MDMA_GetState(&g_lcdDma) == HAL_MDMA_STATE_BUSY) {
        osDelay(1U);
    }

    printf("lcd benchmark: %u full-screen colors, %u rows per chunk\n",
           LCD_TEST_COLOR_COUNT, LCD_TEST_CHUNK_ROWS);

    totalTime = 0U;
    for (uint32_t i = 0U; i < LCD_TEST_COLOR_COUNT; i++) {
        startTime = HAL_GetTick();
        LcdClear(g_lcdTestColors[i]);
        totalTime += HAL_GetTick() - startTime;
    }
    LcdTestPrintResult("lcd clear", totalTime);

    totalTime = 0U;
    for (uint32_t i = 0U; i < LCD_TEST_COLOR_COUNT; i++) {
        LcdTestFillBuffer(buffer, LCD_TEST_CHUNK_PIXELS,
                          g_lcdTestColors[i]);
        startTime = HAL_GetTick();
        LcdTestDrawScreen(buffer, false);
        totalTime += HAL_GetTick() - startTime;
    }
    LcdTestPrintResult("lcd draw", totalTime);

    totalTime = 0U;
    for (uint32_t i = 0U; i < LCD_TEST_COLOR_COUNT; i++) {
        LcdTestFillBuffer(buffer, LCD_TEST_CHUNK_PIXELS,
                          g_lcdTestColors[i]);
        startTime = HAL_GetTick();
        LcdTestDrawScreen(buffer, true);
        totalTime += HAL_GetTick() - startTime;
    }
    LcdTestPrintResult("lcd draw dma", totalTime);

    totalTime = 0U;
    for (uint32_t i = 0U; i < LCD_TEST_COLOR_COUNT; i++) {
        LcdTestFillBuffer(psramBuffer, LCD_TEST_FRAME_PIXELS,
                          g_lcdTestColors[i]);
        startTime = HAL_GetTick();
        LcdTestDrawFullScreen(psramBuffer, false);
        totalTime += HAL_GetTick() - startTime;
    }
    LcdTestPrintResult("lcd psram draw", totalTime);

    totalTime = 0U;
    for (uint32_t i = 0U; i < LCD_TEST_COLOR_COUNT; i++) {
        LcdTestFillBuffer(psramBuffer, LCD_TEST_FRAME_PIXELS,
                          g_lcdTestColors[i]);
        startTime = HAL_GetTick();
        LcdTestDrawFullScreen(psramBuffer, true);
        totalTime += HAL_GetTick() - startTime;
    }
    LcdTestPrintResult("lcd psram draw dma", totalTime);

    EXT_FREE(psramBuffer);
    SRAM_FREE(buffer);
}

static void LcdTestFillBuffer(uint16_t *buffer, uint32_t pixelCount,
                              uint16_t color)
{
    for (uint32_t i = 0U; i < pixelCount; i++) {
        buffer[i] = color;
    }
}

static void LcdTestDrawScreen(const uint16_t *buffer, bool useDma)
{
    uint16_t startY = 0U;

    while (startY < LCD_DISPLAY_HEIGHT) {
        uint16_t endY = startY + LCD_TEST_CHUNK_ROWS - 1U;

        if (endY >= LCD_DISPLAY_HEIGHT) {
            endY = LCD_DISPLAY_HEIGHT - 1U;
        }

        if (useDma) {
            ASSERT(LcdDrawDma(0U, startY, LCD_DISPLAY_WIDTH - 1U, endY,
                              buffer, LcdTestDmaComplete,
                              g_lcdTestDmaSemaphore));
            ASSERT(osSemaphoreAcquire(g_lcdTestDmaSemaphore,
                                      osWaitForever) == osOK);
        } else {
            LcdDraw(0U, startY, LCD_DISPLAY_WIDTH - 1U, endY, buffer);
        }
        startY = endY + 1U;
    }
}

static void LcdTestDrawFullScreen(const uint16_t *buffer, bool useDma)
{
    if (useDma) {
        ASSERT(LcdDrawDma(0U, 0U, LCD_DISPLAY_WIDTH - 1U,
                          LCD_DISPLAY_HEIGHT - 1U, buffer,
                          LcdTestDmaComplete, g_lcdTestDmaSemaphore));
        ASSERT(osSemaphoreAcquire(g_lcdTestDmaSemaphore,
                                  osWaitForever) == osOK);
    } else {
        LcdDraw(0U, 0U, LCD_DISPLAY_WIDTH - 1U,
                LCD_DISPLAY_HEIGHT - 1U, buffer);
    }
}

static void LcdTestDmaComplete(void *argument)
{
    osSemaphoreRelease((osSemaphoreId_t)argument);
}

static void LcdTestPrintResult(const char *name, uint32_t totalTimeMs)
{
    uint32_t fpsTimes10 = 0U;

    if (totalTimeMs != 0U) {
        fpsTimes10 = (LCD_TEST_COLOR_COUNT * 10000U) / totalTimeMs;
    }

    printf("%s: total=%lu ms, average=%lu.%lu ms/screen, fps=%lu.%lu\n",
           name,
           (unsigned long)totalTimeMs,
           (unsigned long)(totalTimeMs / LCD_TEST_COLOR_COUNT),
           (unsigned long)(totalTimeMs % LCD_TEST_COLOR_COUNT),
           (unsigned long)(fpsTimes10 / 10U),
           (unsigned long)(fpsTimes10 % 10U));
}

static void LcdWriteCommand(uint8_t command)
{
    LCD_COMMAND_REG = command;
}

static void LcdWriteParameter(uint8_t parameter)
{
    LCD_DATA_REG = parameter;
}

static void LcdSetAddress(uint16_t startX, uint16_t startY, uint16_t endX,
                          uint16_t endY)
{
    LcdWriteCommand(0x2AU);
    LcdWriteParameter((uint8_t)(startX >> 8));
    LcdWriteParameter((uint8_t)startX);
    LcdWriteParameter((uint8_t)(endX >> 8));
    LcdWriteParameter((uint8_t)endX);

    LcdWriteCommand(0x2BU);
    LcdWriteParameter((uint8_t)(startY >> 8));
    LcdWriteParameter((uint8_t)startY);
    LcdWriteParameter((uint8_t)(endY >> 8));
    LcdWriteParameter((uint8_t)endY);

    LcdWriteCommand(0x2CU);
}

static void LcdConfig(void)
{
    HAL_Delay(120U);

    LcdWriteCommand(0xF7U);
    LcdWriteParameter(0xA9U);
    LcdWriteParameter(0x51U);
    LcdWriteParameter(0x2CU);
    LcdWriteParameter(0x82U);

    LcdWriteCommand(0x36U);
    /* Keep the current scan direction and let the LCD controller convert RGB565 to BGR565. */
    LcdWriteParameter(0x48U);

    LcdWriteCommand(0xB4U);
    LcdWriteParameter(0x02U);

    LcdWriteCommand(0xB1U);
    LcdWriteParameter(0xA0U);
    LcdWriteParameter(0x11U);

    LcdWriteCommand(0xC0U);
    LcdWriteParameter(0x0FU);
    LcdWriteParameter(0x0FU);

    LcdWriteCommand(0xC1U);
    LcdWriteParameter(0x41U);

    LcdWriteCommand(0xC2U);
    LcdWriteParameter(0x22U);

    LcdWriteCommand(0xB7U);
    LcdWriteParameter(0xC6U);

    LcdWriteCommand(0xC5U);
    LcdWriteParameter(0x00U);
    LcdWriteParameter(0x22U);
    LcdWriteParameter(0x80U);

    LcdWriteCommand(0xE0U);
    LcdWriteParameter(0x00U);
    LcdWriteParameter(0x08U);
    LcdWriteParameter(0x0CU);
    LcdWriteParameter(0x02U);
    LcdWriteParameter(0x0EU);
    LcdWriteParameter(0x04U);
    LcdWriteParameter(0x30U);
    LcdWriteParameter(0x45U);
    LcdWriteParameter(0x47U);
    LcdWriteParameter(0x04U);
    LcdWriteParameter(0x0CU);
    LcdWriteParameter(0x0AU);
    LcdWriteParameter(0x2EU);
    LcdWriteParameter(0x34U);
    LcdWriteParameter(0x0FU);

    LcdWriteCommand(0xE1U);
    LcdWriteParameter(0x00U);
    LcdWriteParameter(0x11U);
    LcdWriteParameter(0x0DU);
    LcdWriteParameter(0x01U);
    LcdWriteParameter(0x0FU);
    LcdWriteParameter(0x05U);
    LcdWriteParameter(0x39U);
    LcdWriteParameter(0x36U);
    LcdWriteParameter(0x51U);
    LcdWriteParameter(0x06U);
    LcdWriteParameter(0x0FU);
    LcdWriteParameter(0x0DU);
    LcdWriteParameter(0x33U);
    LcdWriteParameter(0x37U);
    LcdWriteParameter(0x0FU);

    LcdWriteCommand(0x21U);

    /* 16-bit MCU interface, RGB565: one FMC halfword per pixel. */
    LcdWriteCommand(0x3AU);
    LcdWriteParameter(0x55U);

    LcdWriteCommand(0x11U);
    HAL_Delay(120U);
    LcdWriteCommand(0x29U);
    HAL_Delay(50U);
}
