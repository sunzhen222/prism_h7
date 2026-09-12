#include "drv_sd.h"

#include <stdio.h>

#include "cmsis_os2.h"
#include "stm32h7xx_hal.h"
#include "user_assert.h"

#define SD_TRANSFER_TIMEOUT_MS 5000U
#define SD_CLOCK_DIV           2
#define SD_DETECT_PORT         GPIOC
#define SD_DETECT_PIN          GPIO_PIN_8

static SD_HandleTypeDef g_sdHandle;
static HAL_SD_CardInfoTypeDef g_sdCardInfo;
static osMutexId_t g_sdMutex;
static bool g_sdReady;

static void SdGpioInit(void);
static void SdPrintCardInfo(void);

void SdInit(void)
{
    SdGpioInit();
    g_sdMutex = osMutexNew(NULL);
    ASSERT(g_sdMutex != NULL);
}

bool SdIsInserted(void)
{
    return HAL_GPIO_ReadPin(SD_DETECT_PORT, SD_DETECT_PIN) == GPIO_PIN_RESET;
}

bool SdIsReady(void)
{
    return g_sdReady && SdIsInserted();
}

bool SdCardInitialize(void)
{
    if (!SdIsInserted()) {
        g_sdReady = false;
        return false;
    }

    if (g_sdReady) {
        return true;
    }

    g_sdHandle.Instance = SDMMC2;
    g_sdHandle.Init.ClockEdge = SDMMC_CLOCK_EDGE_RISING;
    g_sdHandle.Init.ClockPowerSave = SDMMC_CLOCK_POWER_SAVE_DISABLE;
    g_sdHandle.Init.BusWide = SDMMC_BUS_WIDE_4B;
    g_sdHandle.Init.HardwareFlowControl = SDMMC_HARDWARE_FLOW_CONTROL_ENABLE;
    g_sdHandle.Init.ClockDiv = SD_CLOCK_DIV;

    if (HAL_SD_Init(&g_sdHandle) != HAL_OK) {
        (void)HAL_SD_DeInit(&g_sdHandle);
        g_sdReady = false;
        return false;
    }

    if (HAL_SD_GetCardInfo(&g_sdHandle, &g_sdCardInfo) != HAL_OK) {
        (void)HAL_SD_DeInit(&g_sdHandle);
        g_sdReady = false;
        return false;
    }

    g_sdReady = true;
    SdPrintCardInfo();
    return true;
}

void SdCardDeinit(void)
{
    g_sdReady = false;
    (void)HAL_SD_DeInit(&g_sdHandle);
}

bool SdReadBlocks(uint8_t *data, uint32_t block, uint32_t count)
{
    HAL_StatusTypeDef status;
    osStatus_t lockStatus;
    osStatus_t unlockStatus;
    bool syncOk;

    if ((data == NULL) || (count == 0U) || !SdIsReady() ||
            (block >= g_sdCardInfo.LogBlockNbr) ||
            (count > (g_sdCardInfo.LogBlockNbr - block))) {
        return false;
    }

    lockStatus = osMutexAcquire(g_sdMutex, osWaitForever);
    if (lockStatus != osOK) {
        printf("sd read failed: mutex lock error=%d\n", (int)lockStatus);
        return false;
    }

    status = HAL_SD_ReadBlocks(&g_sdHandle, data, block, count, SD_TRANSFER_TIMEOUT_MS);
    syncOk = false;
    if (status == HAL_OK) {
        syncOk = SdSync(SD_TRANSFER_TIMEOUT_MS);
    }
    unlockStatus = osMutexRelease(g_sdMutex);
    if (unlockStatus != osOK) {
        printf("sd read failed: mutex unlock error=%d\n", (int)unlockStatus);
        return false;
    }
    if (status != HAL_OK) {
        printf("sd read failed, status=%u, error=0x%08lx, state=%u\n", (unsigned int)status, (unsigned long)g_sdHandle.ErrorCode, (unsigned int)g_sdHandle.State);
        return false;
    }
    return syncOk;
}

bool SdWriteBlocks(const uint8_t *data, uint32_t block, uint32_t count)
{
    HAL_StatusTypeDef status;
    osStatus_t lockStatus;
    osStatus_t unlockStatus;
    bool syncOk;

    if ((data == NULL) || (count == 0U) || !SdIsReady() ||
            (block >= g_sdCardInfo.LogBlockNbr) ||
            (count > (g_sdCardInfo.LogBlockNbr - block))) {
        return false;
    }

    lockStatus = osMutexAcquire(g_sdMutex, osWaitForever);
    if (lockStatus != osOK) {
        printf("sd write failed: mutex lock error=%d\n", (int)lockStatus);
        return false;
    }

    status = HAL_SD_WriteBlocks(&g_sdHandle, data, block, count, SD_TRANSFER_TIMEOUT_MS);
    syncOk = false;
    if (status == HAL_OK) {
        syncOk = SdSync(SD_TRANSFER_TIMEOUT_MS);
    }
    unlockStatus = osMutexRelease(g_sdMutex);
    if (unlockStatus != osOK) {
        printf("sd write failed: mutex unlock error=%d\n", (int)unlockStatus);
        return false;
    }
    if (status != HAL_OK) {
        printf("sd write failed, status=%u, error=0x%08lx, state=%u\n", (unsigned int)status, (unsigned long)g_sdHandle.ErrorCode, (unsigned int)g_sdHandle.State);
        return false;
    }
    return syncOk;
}

bool SdSync(uint32_t timeoutMs)
{
    uint32_t startTick = HAL_GetTick();

    if (!SdIsReady()) {
        return false;
    }

    do {
        if (HAL_SD_GetCardState(&g_sdHandle) == HAL_SD_CARD_TRANSFER) {
            return true;
        }
    } while (SdIsInserted() &&
             ((HAL_GetTick() - startTick) < timeoutMs));

    return false;
}

uint32_t SdBlockCount(void)
{
    return SdIsReady() ? g_sdCardInfo.LogBlockNbr : 0U;
}

void HAL_SD_MspInit(SD_HandleTypeDef *handle)
{
    GPIO_InitTypeDef gpioInit = {0};
    RCC_PeriphCLKInitTypeDef clockInit = {0};

    if ((handle == NULL) || (handle->Instance != SDMMC2)) {
        return;
    }

    clockInit.PeriphClockSelection = RCC_PERIPHCLK_SDMMC;
    clockInit.SdmmcClockSelection = RCC_SDMMCCLKSOURCE_PLL;
    if (HAL_RCCEx_PeriphCLKConfig(&clockInit) != HAL_OK) {
        return;
    }

    __HAL_RCC_SDMMC2_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpioInit.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    gpioInit.Mode = GPIO_MODE_AF_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpioInit.Alternate = GPIO_AF11_SDMMC2;
    HAL_GPIO_Init(GPIOD, &gpioInit);

    gpioInit.Pin = GPIO_PIN_9 | GPIO_PIN_10;
    gpioInit.Alternate = GPIO_AF11_SDMMC2;
    HAL_GPIO_Init(GPIOG, &gpioInit);

    gpioInit.Pin = GPIO_PIN_11;
    gpioInit.Alternate = GPIO_AF10_SDMMC2;
    HAL_GPIO_Init(GPIOG, &gpioInit);

    gpioInit.Pin = GPIO_PIN_4;
    gpioInit.Alternate = GPIO_AF9_SDMMC2;
    HAL_GPIO_Init(GPIOB, &gpioInit);
}

void HAL_SD_MspDeInit(SD_HandleTypeDef *handle)
{
    if ((handle == NULL) || (handle->Instance != SDMMC2)) {
        return;
    }

    __HAL_RCC_SDMMC2_CLK_DISABLE();
    HAL_GPIO_DeInit(GPIOD, GPIO_PIN_6 | GPIO_PIN_7);
    HAL_GPIO_DeInit(GPIOG, GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11);
    HAL_GPIO_DeInit(GPIOB, GPIO_PIN_4);
}

static void SdGpioInit(void)
{
    GPIO_InitTypeDef gpioInit = {0};

    __HAL_RCC_GPIOC_CLK_ENABLE();
    gpioInit.Pin = SD_DETECT_PIN;
    gpioInit.Mode = GPIO_MODE_INPUT;
    gpioInit.Pull = GPIO_PULLUP;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(SD_DETECT_PORT, &gpioInit);
}

static void SdPrintCardInfo(void)
{
    unsigned long capacityMb;

    capacityMb = (unsigned long)
                 (((uint64_t)g_sdCardInfo.LogBlockNbr * SD_BLOCK_SIZE) /
                  (1024U * 1024U));
    printf("sd card ready, blocks=%lu, block size=%lu, capacity=%lu mb\n",
           (unsigned long)g_sdCardInfo.LogBlockNbr,
           (unsigned long)g_sdCardInfo.LogBlockSize, capacityMb);
}

int32_t SdCheckConnection(void)
{
    uint32_t sector[128];
    osStatus_t lockStatus;
    HAL_StatusTypeDef status;
    bool ready;
    bool inserted = SdIsInserted();
    int32_t result = -1;
    if (!inserted) {
        return 1;
    }
    lockStatus = osMutexAcquire(g_sdMutex, 0);
    if (lockStatus != osOK) {
        return 2;
    }
    /* Card initialization belongs to the background card manager. Do not
     * repeat HAL initialization here: its internal waits exceed our budget. */
    ready = g_sdReady;
    if (ready && (g_sdCardInfo.LogBlockNbr > 0) && (g_sdCardInfo.LogBlockSize == 512) && ((g_sdHandle.Instance->CLKCR & SDMMC_CLKCR_WIDBUS) == SDMMC_BUS_WIDE_4B)) {
        status = HAL_SD_ReadBlocks(&g_sdHandle, (uint8_t *)sector, 0, 1, 1000);
        if (status == HAL_OK) {
            result = 0;
        }
    }
    osMutexRelease(g_sdMutex);
    return result;
}
