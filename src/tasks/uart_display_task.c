#include "uart_display_task.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmd_task.h"
#include "cmsis_os2.h"
#include "drv_uart.h"
#include "stm32h7xx_hal.h"
#include "test_cmd.h"
#include "uart_display.h"
#include "user_assert.h"

#define UART_DISPLAY_CONTROL_THREAD_FLAG 0x00000002
#define UART_DISPLAY_SWITCH_DELAY_MS     200
#define UART_DISPLAY_IDLE_TIMEOUT_MS     3000
#define UART_DISPLAY_WAIT_INTERVAL_MS    50
#define UART_DISPLAY_RX_CHUNK_SIZE       4096
#define UART_DISPLAY_REQUEST_QUEUE_DEPTH 1

typedef enum {
    UART_DISPLAY_MODE_NORMAL = 0,
    UART_DISPLAY_MODE_SWITCHING,
    UART_DISPLAY_MODE_IMAGE,
} UartDisplayMode_t;

typedef struct {
    uint32_t baudRate;
    uint16_t width;
    uint16_t height;
} UartDisplayRequest_t;

static void UartDisplayTask(void *argument);
static void UartDisplayCommand(int argc, char *argv[]);
static bool UartDisplayParseUnsigned(const char *text, uint32_t *value);
static bool UartDisplayBaudRateSupported(uint32_t baudRate);
static void UartDisplayProcessNormalRx(void);
static UartDisplayAction_t UartDisplayProcessImageRx(uint32_t *lastRxTick);
static void UartDisplayHandleStart(const UartDisplayRequest_t *request);
static void UartDisplayHandleRxError(uint32_t *lastRxTick);
static void UartDisplayExitImageMode(void);
static void UartDisplayRestoreNormalMode(void);

static osThreadId_t g_uartDisplayTaskId;
static osMessageQueueId_t g_uartDisplayRequestQueue;
static volatile UartDisplayMode_t g_uartDisplayMode;
static volatile bool g_uartDisplayEnabled;
static uint8_t g_uartDisplayRxChunk[UART_DISPLAY_RX_CHUNK_SIZE] __attribute__((aligned(32)));

void CreateUartDisplayTask(void)
{
    const osThreadAttr_t taskAttributes = {
        .name = "UartDisplayTask",
        .priority = osPriorityHigh,
        .stack_size = 3072,
    };

    UartDisplayInit();
    g_uartDisplayRequestQueue = osMessageQueueNew(UART_DISPLAY_REQUEST_QUEUE_DEPTH, sizeof(UartDisplayRequest_t), NULL);
    ASSERT(g_uartDisplayRequestQueue != NULL);
    g_uartDisplayTaskId = osThreadNew(UartDisplayTask, NULL, &taskAttributes);
    ASSERT(g_uartDisplayTaskId != NULL);
    Uart1SetRxTask(g_uartDisplayTaskId);
    RegisterTestCmd("uart display:", UartDisplayCommand);
}

void UartDisplaySetEnabled(bool enabled)
{
    uint32_t threadFlags;

    g_uartDisplayEnabled = enabled;
    threadFlags = osThreadFlagsSet(g_uartDisplayTaskId, UART_DISPLAY_CONTROL_THREAD_FLAG);
    if ((threadFlags & osFlagsError) != 0) {
        printf("uart display control failed\n");
    }
}

bool UartDisplayIsEnabled(void)
{
    return g_uartDisplayEnabled;
}

static void UartDisplayTask(void *argument)
{
    UartDisplayRequest_t request;
    UartDisplayAction_t action;
    osStatus_t requestStatus;
    uint32_t flags;
    uint32_t waitTimeout;
    uint32_t lastRxTick = 0;
    uint32_t currentTick;
    bool rxError;
    bool rxStarted;

    (void)argument;
    for (;;) {
        if (g_uartDisplayMode == UART_DISPLAY_MODE_IMAGE) {
            waitTimeout = UART_DISPLAY_WAIT_INTERVAL_MS;
        } else {
            waitTimeout = osWaitForever;
        }
        flags = osThreadFlagsWait(UART1_RX_THREAD_FLAG | UART_DISPLAY_CONTROL_THREAD_FLAG, osFlagsWaitAny, waitTimeout);

        if (!g_uartDisplayEnabled && (g_uartDisplayMode == UART_DISPLAY_MODE_IMAGE)) {
            UartDisplayRestoreNormalMode();
            continue;
        }

        if (g_uartDisplayMode == UART_DISPLAY_MODE_NORMAL) {
            if ((flags & UART1_RX_THREAD_FLAG) != 0) {
                UartDisplayProcessNormalRx();
            }
            rxError = Uart1TakeRxError();
            if (rxError) {
                Uart1StopRx();
                rxStarted = Uart1StartRx();
                if (!rxStarted) {
                    printf("uart display normal rx restart failed\n");
                }
            }
            requestStatus = osMessageQueueGet(g_uartDisplayRequestQueue, &request, NULL, 0);
            if ((requestStatus == osOK) && g_uartDisplayEnabled) {
                UartDisplayHandleStart(&request);
                if (g_uartDisplayMode == UART_DISPLAY_MODE_IMAGE) {
                    lastRxTick = HAL_GetTick();
                }
            }
            continue;
        }

        if (g_uartDisplayMode != UART_DISPLAY_MODE_IMAGE) {
            continue;
        }

        action = UartDisplayProcessImageRx(&lastRxTick);
        if (action == UART_DISPLAY_ACTION_STOP) {
            UartDisplayExitImageMode();
            continue;
        }
        if (action == UART_DISPLAY_ACTION_FATAL) {
            UartDisplayRestoreNormalMode();
            continue;
        }

        rxError = Uart1TakeRxError();
        if (rxError) {
            UartDisplayHandleRxError(&lastRxTick);
            continue;
        }

        currentTick = HAL_GetTick();
        if ((currentTick - lastRxTick) >= UART_DISPLAY_IDLE_TIMEOUT_MS) {
            UartDisplayRestoreNormalMode();
        }
    }
}

static void UartDisplayCommand(int argc, char *argv[])
{
    UartDisplayRequest_t request;
    osStatus_t queueStatus;
    uint32_t threadFlags;
    uint32_t width;
    uint32_t height;
    bool parsed;
    bool baudSupported;

    if (!g_uartDisplayEnabled) {
        return;
    }
    if ((argc != 4) || (strcmp(argv[0], "start") != 0)) {
        printf("uart display error %d\n", UART_DISPLAY_ERROR_STATE);
        return;
    }
    if (g_uartDisplayMode != UART_DISPLAY_MODE_NORMAL) {
        printf("uart display error %d\n", UART_DISPLAY_ERROR_STATE);
        return;
    }

    parsed = UartDisplayParseUnsigned(argv[1], &request.baudRate);
    if (!parsed) {
        printf("uart display error %d\n", UART_DISPLAY_ERROR_BAUD_RATE);
        return;
    }
    baudSupported = UartDisplayBaudRateSupported(request.baudRate);
    if (!baudSupported) {
        printf("uart display error %d\n", UART_DISPLAY_ERROR_BAUD_RATE);
        return;
    }

    parsed = UartDisplayParseUnsigned(argv[2], &width);
    if (parsed) {
        parsed = UartDisplayParseUnsigned(argv[3], &height);
    }
    if (!parsed || (width == 0) || (width > 320) || (height == 0) || (height > 480)) {
        printf("uart display error %d\n", UART_DISPLAY_ERROR_DIMENSIONS);
        return;
    }
    request.width = (uint16_t)width;
    request.height = (uint16_t)height;

    queueStatus = osMessageQueuePut(g_uartDisplayRequestQueue, &request, 0, 0);
    if (queueStatus != osOK) {
        printf("uart display error %d\n", UART_DISPLAY_ERROR_STATE);
        return;
    }
    threadFlags = osThreadFlagsSet(g_uartDisplayTaskId, UART_DISPLAY_CONTROL_THREAD_FLAG);
    if ((threadFlags & osFlagsError) != 0) {
        osMessageQueueGet(g_uartDisplayRequestQueue, &request, NULL, 0);
        printf("uart display error %d\n", UART_DISPLAY_ERROR_INTERNAL);
    }
}

static bool UartDisplayParseUnsigned(const char *text, uint32_t *value)
{
    char *end;
    unsigned long parsedValue;

    if ((text == NULL) || (value == NULL) || (*text == '\0')) {
        return false;
    }
    parsedValue = strtoul(text, &end, 10);
    if ((end == text) || (*end != '\0')) {
        return false;
    }
    *value = (uint32_t)parsedValue;
    return true;
}

static bool UartDisplayBaudRateSupported(uint32_t baudRate)
{
    static const uint32_t supportedBaudRates[] = {921600, 1000000, 2000000, 3000000, 4000000, 6000000, 9000000, 15000000};
    uint32_t index;

    for (index = 0; index < (sizeof(supportedBaudRates) / sizeof(supportedBaudRates[0])); index++) {
        if (baudRate == supportedBaudRates[index]) {
            return true;
        }
    }
    return false;
}

static void UartDisplayProcessNormalRx(void)
{
    uint32_t readCount;
    uint32_t index;

    readCount = Uart1Read(g_uartDisplayRxChunk, sizeof(g_uartDisplayRxChunk));
    while (readCount > 0) {
        for (index = 0; index < readCount; index++) {
            TestCmdRcvByte(g_uartDisplayRxChunk[index]);
        }
        readCount = Uart1Read(g_uartDisplayRxChunk, sizeof(g_uartDisplayRxChunk));
    }
}

static UartDisplayAction_t UartDisplayProcessImageRx(uint32_t *lastRxTick)
{
    UartDisplayAction_t action = UART_DISPLAY_ACTION_CONTINUE;
    uint32_t readCount;

    readCount = Uart1Read(g_uartDisplayRxChunk, sizeof(g_uartDisplayRxChunk));
    while ((readCount > 0) && (action == UART_DISPLAY_ACTION_CONTINUE)) {
        *lastRxTick = HAL_GetTick();
        action = UartDisplayProcessData(g_uartDisplayRxChunk, readCount);
        readCount = Uart1Read(g_uartDisplayRxChunk, sizeof(g_uartDisplayRxChunk));
    }
    return action;
}

static void UartDisplayHandleStart(const UartDisplayRequest_t *request)
{
    UartDisplayError_t openError;
    bool baudRateSet;
    bool rxStarted;
    bool readySent;
    bool switchSent;
    char switchMessage[96];
    int switchMessageLength;
    uint32_t switchStartTick;
    uint32_t elapsed;

    if (!g_uartDisplayEnabled) {
        return;
    }
    g_uartDisplayMode = UART_DISPLAY_MODE_SWITCHING;
    openError = UartDisplayOpen(request->width, request->height);
    if (openError != UART_DISPLAY_ERROR_NONE) {
        g_uartDisplayMode = UART_DISPLAY_MODE_NORMAL;
        printf("uart display error %d\n", openError);
        return;
    }

    switchMessageLength = snprintf(switchMessage, sizeof(switchMessage), "uart display switch %lu %u %u %u\n", (unsigned long)request->baudRate, request->width, request->height, UART_DISPLAY_SWITCH_DELAY_MS);
    if ((switchMessageLength <= 0) || ((size_t)switchMessageLength >= sizeof(switchMessage))) {
        UartDisplayClose();
        g_uartDisplayMode = UART_DISPLAY_MODE_NORMAL;
        printf("uart display error %d\n", UART_DISPLAY_ERROR_INTERNAL);
        return;
    }
    switchSent = Uart1TransmitAndDisableLogs((const uint8_t *)switchMessage, (uint32_t)switchMessageLength);
    if (!switchSent) {
        UartDisplayClose();
        g_uartDisplayMode = UART_DISPLAY_MODE_NORMAL;
        printf("uart display error %d\n", UART_DISPLAY_ERROR_UART);
        return;
    }
    switchStartTick = HAL_GetTick();
    Uart1StopRx();
    TestCmdResetReceiver();

    elapsed = HAL_GetTick() - switchStartTick;
    if (elapsed < UART_DISPLAY_SWITCH_DELAY_MS) {
        osDelay(UART_DISPLAY_SWITCH_DELAY_MS - elapsed);
    }
    if (!g_uartDisplayEnabled) {
        UartDisplayRestoreNormalMode();
        return;
    }
    baudRateSet = Uart1SetBaudRate(request->baudRate);
    if (!baudRateSet) {
        UartDisplayRestoreNormalMode();
        return;
    }
    rxStarted = Uart1StartRx();
    if (!rxStarted) {
        UartDisplayRestoreNormalMode();
        return;
    }
    readySent = UartDisplaySendReady(request->baudRate);
    if (!readySent) {
        UartDisplayRestoreNormalMode();
        return;
    }
    g_uartDisplayMode = UART_DISPLAY_MODE_IMAGE;
}

static void UartDisplayHandleRxError(uint32_t *lastRxTick)
{
    bool rxStarted;
    bool nackSent;

    nackSent = UartDisplaySendNack(UartDisplayGetCurrentSequence(), UART_DISPLAY_ERROR_UART);
    if (!nackSent) {
        UartDisplayRestoreNormalMode();
        return;
    }
    Uart1StopRx();
    UartDisplayResetReception();
    rxStarted = Uart1StartRx();
    if (!rxStarted) {
        UartDisplayRestoreNormalMode();
        return;
    }
    *lastRxTick = HAL_GetTick();
}

static void UartDisplayExitImageMode(void)
{
    UartDisplayRestoreNormalMode();
}

static void UartDisplayRestoreNormalMode(void)
{
    bool baudRateSet;
    bool rxStarted;

    g_uartDisplayMode = UART_DISPLAY_MODE_SWITCHING;
    Uart1StopRx();
    baudRateSet = Uart1SetBaudRate(Uart1GetNormalBaudRate());
    TestCmdResetReceiver();
    if (baudRateSet) {
        rxStarted = Uart1StartRx();
    } else {
        rxStarted = false;
    }
    UartDisplayClose();
    Uart1SetLogEnabled(true);
    g_uartDisplayMode = UART_DISPLAY_MODE_NORMAL;
    if (!rxStarted) {
        printf("uart display uart restore failed\n");
    }
}
