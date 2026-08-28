#include "drv_uart.h"

#include "cmd_task.h"
#include "at_command.h"
#include "stm32h7xx_hal.h"
#include "user_assert.h"
#include "user_utils.h"

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart4;

static uint8_t g_uart1RxByte;
static uint8_t g_uart4RxByte;

static void Usart1Init(void);
static void Uart4Init(void);

void UartInit(void)
{
    Usart1Init();
    Uart4Init();
}

void UartStart(void)
{
    ASSERT(HAL_UART_Receive_IT(&huart1, &g_uart1RxByte, 1) == HAL_OK);
    ASSERT(HAL_UART_Receive_IT(&huart4, &g_uart4RxByte, 1) == HAL_OK);
}

static void Usart1Init(void)
{
    GPIO_InitTypeDef gpioInit = {0};
    RCC_PeriphCLKInitTypeDef clockInit = {0};

    huart1.Instance = USART1;
    huart1.Init.BaudRate = 4000000;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    huart1.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    huart1.Init.ClockPrescaler = UART_PRESCALER_DIV1;
    huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;

    clockInit.PeriphClockSelection = RCC_PERIPHCLK_USART1;
    clockInit.Usart16ClockSelection = RCC_USART16910CLKSOURCE_D2PCLK2;
    ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);

    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpioInit.Pin = GPIO_PIN_14 | GPIO_PIN_15;
    gpioInit.Mode = GPIO_MODE_AF_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpioInit.Alternate = GPIO_AF4_USART1;
    HAL_GPIO_Init(GPIOB, &gpioInit);

    HAL_NVIC_SetPriority(USART1_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(USART1_IRQn);

    ASSERT(HAL_UART_Init(&huart1) == HAL_OK);
    ASSERT(HAL_UARTEx_SetTxFifoThreshold(&huart1,
                                         UART_TXFIFO_THRESHOLD_1_8) == HAL_OK);
    ASSERT(HAL_UARTEx_SetRxFifoThreshold(&huart1,
                                         UART_RXFIFO_THRESHOLD_1_8) == HAL_OK);
    ASSERT(HAL_UARTEx_DisableFifoMode(&huart1) == HAL_OK);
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
    clockInit.Usart234578ClockSelection =
        RCC_USART234578CLKSOURCE_D2PCLK1;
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
    ASSERT(HAL_UARTEx_SetTxFifoThreshold(&huart4,
                                         UART_TXFIFO_THRESHOLD_1_8) == HAL_OK);
    ASSERT(HAL_UARTEx_SetRxFifoThreshold(&huart4,
                                         UART_RXFIFO_THRESHOLD_1_8) == HAL_OK);
    ASSERT(HAL_UARTEx_DisableFifoMode(&huart4) == HAL_OK);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart->Instance == USART1) {
        uint8_t receivedByte = g_uart1RxByte;

        (void)HAL_UART_Receive_IT(uart, &g_uart1RxByte, 1);
        TestCmdRcvByte(receivedByte);
    } else if (uart->Instance == UART4) {
        uint8_t receivedByte = g_uart4RxByte;

        (void)HAL_UART_Receive_IT(uart, &g_uart4RxByte, 1);
        AtCommandByteReceived(receivedByte);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    if (uart->Instance == USART1) {
        (void)HAL_UART_Receive_IT(uart, &g_uart1RxByte, 1);
    } else if (uart->Instance == UART4) {
        (void)HAL_UART_Receive_IT(uart, &g_uart4RxByte, 1);
    }
}


int _write(int fd, char *pBuffer, int size)
{
    UNUSED(fd);
    HAL_UART_Transmit(&huart1, (uint8_t *)pBuffer, size, 1000);
    return size;
}
