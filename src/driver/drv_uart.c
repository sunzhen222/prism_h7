#include "drv_uart.h"

#include "at_command.h"
#include "cmsis_os2.h"
#include "user_assert.h"
#include "user_utils.h"

#define UART1_NORMAL_BAUD_RATE                    921600
#define UART1_RX_DMA_BUFFER_SIZE                  (16 * 1024)
#define UART1_TX_TIMEOUT_MS                       5000
#define UART1_OVERSAMPLING_16_MAX_BAUD_RATE       11250000

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart4;

static DMA_HandleTypeDef g_uart1RxDma;
static uint8_t g_uart1RxDmaBuffer[UART1_RX_DMA_BUFFER_SIZE] __attribute__((section(".d2_ram"), aligned(32)));
static uint8_t g_uart4RxByte;
static volatile uint32_t g_uart1ProducedCount;
static uint32_t g_uart1ConsumedCount;
static uint32_t g_uart1DmaPosition;
static volatile bool g_uart1RxError;
static volatile bool g_uart1LogEnabled = true;
static osThreadId_t g_uart1RxTaskId;
static osMutexId_t g_uart1TxMutex;

static void Usart1Init(void);
static void Uart4Init(void);
static bool Uart1ApplyBaudRate(uint32_t baudRate);
static bool Uart1WaitTxComplete(uint32_t timeout);
static void Uart1UpdateProducer(uint32_t dmaPosition);
static void Uart1NotifyRxTask(void);

void UartInit(void)
{
    g_uart1TxMutex = osMutexNew(NULL);
    ASSERT(g_uart1TxMutex != NULL);

    Usart1Init();
    Uart4Init();
}

void UartStart(void)
{
    bool rxStarted;
    HAL_StatusTypeDef uart4Status;

    rxStarted = Uart1StartRx();
    ASSERT(rxStarted);
    uart4Status = HAL_UART_Receive_IT(&huart4, &g_uart4RxByte, 1);
    ASSERT(uart4Status == HAL_OK);
}

void Uart1SetRxTask(osThreadId_t taskId)
{
    g_uart1RxTaskId = taskId;
}

bool Uart1StartRx(void)
{
    HAL_StatusTypeDef status;

    g_uart1ProducedCount = 0;
    g_uart1ConsumedCount = 0;
    g_uart1DmaPosition = 0;
    g_uart1RxError = false;
    status = HAL_UARTEx_ReceiveToIdle_DMA(&huart1, g_uart1RxDmaBuffer, UART1_RX_DMA_BUFFER_SIZE);
    return status == HAL_OK;
}

void Uart1StopRx(void)
{
    HAL_UART_AbortReceive(&huart1);
    g_uart1ProducedCount = 0;
    g_uart1ConsumedCount = 0;
    g_uart1DmaPosition = 0;
}

uint32_t Uart1Read(uint8_t *buffer, uint32_t bufferSize)
{
    uint32_t producedCount;
    uint32_t availableCount;
    uint32_t readCount;
    uint32_t readPosition;
    uint32_t firstCount;

    if ((buffer == NULL) || (bufferSize == 0)) {
        return 0;
    }

    producedCount = g_uart1ProducedCount;
    availableCount = producedCount - g_uart1ConsumedCount;
    if (availableCount > UART1_RX_DMA_BUFFER_SIZE) {
        g_uart1RxError = true;
        g_uart1ConsumedCount = producedCount;
        return 0;
    }

    readCount = availableCount;
    if (readCount > bufferSize) {
        readCount = bufferSize;
    }
    if (readCount == 0) {
        return 0;
    }

    readPosition = g_uart1ConsumedCount % UART1_RX_DMA_BUFFER_SIZE;
    firstCount = UART1_RX_DMA_BUFFER_SIZE - readPosition;
    if (firstCount > readCount) {
        firstCount = readCount;
    }
    memcpy(buffer, &g_uart1RxDmaBuffer[readPosition], firstCount);
    if (firstCount < readCount) {
        memcpy(buffer + firstCount, g_uart1RxDmaBuffer, readCount - firstCount);
    }
    g_uart1ConsumedCount += readCount;
    return readCount;
}

bool Uart1TakeRxError(void)
{
    bool error = g_uart1RxError;

    g_uart1RxError = false;
    return error;
}

bool Uart1SetBaudRate(uint32_t baudRate)
{
    Uart1StopRx();
    return Uart1ApplyBaudRate(baudRate);
}

uint32_t Uart1GetNormalBaudRate(void)
{
    return UART1_NORMAL_BAUD_RATE;
}

void Uart1SetLogEnabled(bool enabled)
{
    osStatus_t mutexStatus;

    mutexStatus = osMutexAcquire(g_uart1TxMutex, osWaitForever);
    if (mutexStatus != osOK) {
        return;
    }
    g_uart1LogEnabled = enabled;
    osMutexRelease(g_uart1TxMutex);
}

bool Uart1TransmitAndDisableLogs(const uint8_t *data, uint32_t size)
{
    osStatus_t mutexStatus;
    HAL_StatusTypeDef transmitStatus;

    if ((data == NULL) || (size == 0) || (size > UINT16_MAX)) {
        return false;
    }
    mutexStatus = osMutexAcquire(g_uart1TxMutex, osWaitForever);
    if (mutexStatus != osOK) {
        return false;
    }
    transmitStatus = HAL_UART_Transmit(&huart1, data, (uint16_t)size, UART1_TX_TIMEOUT_MS);
    if (transmitStatus == HAL_OK) {
        g_uart1LogEnabled = false;
    }
    osMutexRelease(g_uart1TxMutex);
    return transmitStatus == HAL_OK;
}

bool Uart1DisplayTransmit(const uint8_t *data, uint32_t size, uint32_t timeout)
{
    osStatus_t mutexStatus;
    HAL_StatusTypeDef transmitStatus;

    if ((data == NULL) || (size == 0) || (size > UINT16_MAX)) {
        return false;
    }

    mutexStatus = osMutexAcquire(g_uart1TxMutex, osWaitForever);
    if (mutexStatus != osOK) {
        return false;
    }
    transmitStatus = HAL_UART_Transmit(&huart1, data, (uint16_t)size, timeout);
    osMutexRelease(g_uart1TxMutex);
    return transmitStatus == HAL_OK;
}

void Uart1DmaIrqHandler(void)
{
    HAL_DMA_IRQHandler(&g_uart1RxDma);
}

static void Usart1Init(void)
{
    GPIO_InitTypeDef gpioInit = {0};

    huart1.Instance = USART1;
    huart1.Init.BaudRate = UART1_NORMAL_BAUD_RATE;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    huart1.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    huart1.Init.ClockPrescaler = UART_PRESCALER_DIV1;
    huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;

    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();
    __HAL_RCC_D2SRAM1_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpioInit.Pin = GPIO_PIN_14 | GPIO_PIN_15;
    gpioInit.Mode = GPIO_MODE_AF_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpioInit.Alternate = GPIO_AF4_USART1;
    HAL_GPIO_Init(GPIOB, &gpioInit);

    g_uart1RxDma.Instance = DMA1_Stream2;
    g_uart1RxDma.Init.Request = DMA_REQUEST_USART1_RX;
    g_uart1RxDma.Init.Direction = DMA_PERIPH_TO_MEMORY;
    g_uart1RxDma.Init.PeriphInc = DMA_PINC_DISABLE;
    g_uart1RxDma.Init.MemInc = DMA_MINC_ENABLE;
    g_uart1RxDma.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    g_uart1RxDma.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    g_uart1RxDma.Init.Mode = DMA_CIRCULAR;
    g_uart1RxDma.Init.Priority = DMA_PRIORITY_VERY_HIGH;
    g_uart1RxDma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    ASSERT(HAL_DMA_Init(&g_uart1RxDma) == HAL_OK);
    __HAL_LINKDMA(&huart1, hdmarx, g_uart1RxDma);

    HAL_NVIC_SetPriority(DMA1_Stream2_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream2_IRQn);
    HAL_NVIC_SetPriority(USART1_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(USART1_IRQn);

    ASSERT(Uart1ApplyBaudRate(UART1_NORMAL_BAUD_RATE));
}

static bool Uart1ApplyBaudRate(uint32_t baudRate)
{
    HAL_StatusTypeDef status;
    bool txComplete;

    txComplete = Uart1WaitTxComplete(UART1_TX_TIMEOUT_MS);
    if (!txComplete) {
        return false;
    }
    __HAL_UART_CLEAR_FLAG(&huart1, UART_CLEAR_OREF | UART_CLEAR_NEF | UART_CLEAR_PEF | UART_CLEAR_FEF | UART_CLEAR_IDLEF);

    status = HAL_UART_DeInit(&huart1);
    if (status != HAL_OK) {
        return false;
    }
    huart1.Init.BaudRate = baudRate;
    huart1.Init.OverSampling = baudRate > UART1_OVERSAMPLING_16_MAX_BAUD_RATE ? UART_OVERSAMPLING_8 : UART_OVERSAMPLING_16;
    status = HAL_UART_Init(&huart1);
    if (status != HAL_OK) {
        return false;
    }
    status = HAL_UARTEx_SetTxFifoThreshold(&huart1, UART_TXFIFO_THRESHOLD_1_8);
    if (status != HAL_OK) {
        return false;
    }
    status = HAL_UARTEx_SetRxFifoThreshold(&huart1, UART_RXFIFO_THRESHOLD_1_8);
    if (status != HAL_OK) {
        return false;
    }
    status = HAL_UARTEx_DisableFifoMode(&huart1);
    return status == HAL_OK;
}

static bool Uart1WaitTxComplete(uint32_t timeout)
{
    FlagStatus txFlag;
    uint32_t startTick;
    uint32_t elapsed;

    if (huart1.gState == HAL_UART_STATE_RESET) {
        return true;
    }
    startTick = HAL_GetTick();
    txFlag = __HAL_UART_GET_FLAG(&huart1, UART_FLAG_TC);
    while (txFlag == RESET) {
        elapsed = HAL_GetTick() - startTick;
        if (elapsed >= timeout) {
            return false;
        }
        osDelay(1);
        txFlag = __HAL_UART_GET_FLAG(&huart1, UART_FLAG_TC);
    }
    return true;
}

static void Uart4Init(void)
{
    GPIO_InitTypeDef gpioInit = {0};
    RCC_PeriphCLKInitTypeDef clockInit = {0};

    huart4.Instance = UART4;
    huart4.Init.BaudRate = 115200;
    huart4.Init.WordLength = UART_WORDLENGTH_8B;
    huart4.Init.StopBits = UART_STOPBITS_1;
    huart4.Init.Parity = UART_PARITY_NONE;
    huart4.Init.Mode = UART_MODE_TX_RX;
    huart4.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart4.Init.OverSampling = UART_OVERSAMPLING_16;
    huart4.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    huart4.Init.ClockPrescaler = UART_PRESCALER_DIV1;
    huart4.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;

    clockInit.PeriphClockSelection = RCC_PERIPHCLK_UART4;
    clockInit.Usart234578ClockSelection = RCC_USART234578CLKSOURCE_D2PCLK1;
    ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);

    __HAL_RCC_UART4_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpioInit.Pin = GPIO_PIN_8 | GPIO_PIN_9;
    gpioInit.Mode = GPIO_MODE_AF_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    gpioInit.Alternate = GPIO_AF8_UART4;
    HAL_GPIO_Init(GPIOB, &gpioInit);

    HAL_NVIC_SetPriority(UART4_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(UART4_IRQn);

    ASSERT(HAL_UART_Init(&huart4) == HAL_OK);
    ASSERT(HAL_UARTEx_SetTxFifoThreshold(&huart4, UART_TXFIFO_THRESHOLD_1_8) == HAL_OK);
    ASSERT(HAL_UARTEx_SetRxFifoThreshold(&huart4, UART_RXFIFO_THRESHOLD_1_8) == HAL_OK);
    ASSERT(HAL_UARTEx_DisableFifoMode(&huart4) == HAL_OK);
}

static void Uart1UpdateProducer(uint32_t dmaPosition)
{
    uint32_t delta;

    if (dmaPosition >= UART1_RX_DMA_BUFFER_SIZE) {
        dmaPosition = 0;
    }
    if (dmaPosition >= g_uart1DmaPosition) {
        delta = dmaPosition - g_uart1DmaPosition;
    } else {
        delta = UART1_RX_DMA_BUFFER_SIZE - g_uart1DmaPosition + dmaPosition;
    }
    g_uart1ProducedCount += delta;
    g_uart1DmaPosition = dmaPosition;
    Uart1NotifyRxTask();
}

static void Uart1NotifyRxTask(void)
{
    if (g_uart1RxTaskId != NULL) {
        osThreadFlagsSet(g_uart1RxTaskId, UART1_RX_THREAD_FLAG);
    }
}

void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *uart, uint16_t size)
{
    if (uart->Instance == USART1) {
        Uart1UpdateProducer(size);
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
    HAL_StatusTypeDef status;

    if (uart->Instance == UART4) {
        uint8_t receivedByte = g_uart4RxByte;

        status = HAL_UART_Receive_IT(uart, &g_uart4RxByte, 1);
        if (status != HAL_OK) {
            return;
        }
        AtCommandByteReceived(receivedByte);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    HAL_StatusTypeDef status;

    if (uart->Instance == USART1) {
        g_uart1RxError = true;
        Uart1NotifyRxTask();
    } else if (uart->Instance == UART4) {
        status = HAL_UART_Receive_IT(uart, &g_uart4RxByte, 1);
        UNUSED(status);
    }
}

int _write(int fd, char *pBuffer, int size)
{
    osStatus_t mutexStatus;

    UNUSED(fd);
    if ((pBuffer == NULL) || (size <= 0)) {
        return size;
    }

    mutexStatus = osMutexAcquire(g_uart1TxMutex, osWaitForever);
    if (mutexStatus == osOK) {
        if (g_uart1LogEnabled) {
            HAL_UART_Transmit(&huart1, (uint8_t *)pBuffer, (uint16_t)size, UART1_TX_TIMEOUT_MS);
        }
        osMutexRelease(g_uart1TxMutex);
    }
    return size;
}
