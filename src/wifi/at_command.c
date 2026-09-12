#include "at_command.h"
#include "cmsis_os2.h"
#include "stdio.h"
#include "string.h"
#include "user_assert.h"
#include "ring_buffer.h"
#include "drv_uart.h"
#include "user_msg.h"
#include "drv_power_switch.h"

#define AT_COMMAND_RING_SIZE     (AT_COMMAND_MAX_LENGTH * 4)

static uint8_t g_atCommandRingRawBuffer[AT_COMMAND_RING_SIZE];
static RingBuffer_t g_atCommandRingBuffer;
static osMutexId_t g_atCommandMutex;
static volatile bool g_atCommandMessagePending;

void AtCommandInit(void)
{
    RingBufferInit(&g_atCommandRingBuffer, g_atCommandRingRawBuffer, sizeof(g_atCommandRingRawBuffer));
    g_atCommandMessagePending = false;
    g_atCommandMutex = osMutexNew(NULL);
    ASSERT(g_atCommandMutex != NULL);
}

void AtCommandByteReceived(uint8_t byte)
{
    bool notify = false;
    uint32_t publishResult;

    __disable_irq();
    RingBufferWrite(&g_atCommandRingBuffer, &byte, 1);
    if ((byte == '\n') && !g_atCommandMessagePending) {
        g_atCommandMessagePending = true;
        notify = true;
    }
    __enable_irq();

    if (!notify) {
        return;
    }

    publishResult = PubValueMsg(BACKGROUND_MSG_AT_COMMAND, 0);
    if (publishResult != MSG_SUCCESS) {
        g_atCommandMessagePending = false;
    }
}

void AtCommandMessageHandled(void)
{
    __disable_irq();
    g_atCommandMessagePending = false;
    __enable_irq();
}

void AtCommandLock(void)
{
    osStatus_t status;

    ASSERT(g_atCommandMutex != NULL);
    status = osMutexAcquire(g_atCommandMutex, osWaitForever);
    ASSERT(status == osOK);
}

void AtCommandUnlock(void)
{
    osStatus_t status;

    ASSERT(g_atCommandMutex != NULL);
    status = osMutexRelease(g_atCommandMutex);
    ASSERT(status == osOK);
}

void ClearReceivedAtCommand(void)
{
    __disable_irq();
    RingBufferClear(&g_atCommandRingBuffer);
    __enable_irq();
}

bool HasReceivedAtCommandData(void)
{
    bool hasData;

    __disable_irq();
    hasData = (RingBufferGetUsedSize(&g_atCommandRingBuffer) > 0);
    __enable_irq();

    return hasData;
}

bool GetReceivedAtCommand(char *buffer, uint32_t timeout)
{
    ASSERT(buffer != NULL);

    uint32_t tick = 0;
    uint32_t index = 0;
    bool overflow = false;

    while (1) {
        uint8_t byte = 0;
        bool hasData = false;

        __disable_irq();
        if (RingBufferGetUsedSize(&g_atCommandRingBuffer) > 0) {
            RingBufferRead(&g_atCommandRingBuffer, &byte, 1);
            hasData = true;
        }
        __enable_irq();

        if (hasData) {
            if (!overflow && index < (AT_COMMAND_MAX_LENGTH - 1)) {
                buffer[index] = (char)byte;
                index++;
            } else {
                overflow = true;
            }

            if (byte == '\n') {
                if (index >= (AT_COMMAND_MAX_LENGTH - 1)) {
                    index = AT_COMMAND_MAX_LENGTH - 1;
                }
                buffer[index] = '\0';
                return true;
            }

            continue;
        }

        if (tick >= timeout) {
            break;
        }

        osDelay(1);
        tick++;
    }

    buffer[0] = '\0';
    return false;
}

void ProcessAtCommand(void)
{
    char received[AT_COMMAND_MAX_LENGTH];
    if (GetReceivedAtCommand(received, 0)) {
        printf("received at command: %s", received);
    }
}

void SendAtCommand(const char *cmd)
{
    ASSERT(cmd != NULL);
    uint32_t len = strlen(cmd);
    HAL_UART_Transmit(&huart4, (uint8_t *)cmd, len, 1000);
    char newline[2] = "\r\n";
    HAL_UART_Transmit(&huart4, (uint8_t *)newline, 2, 1000);
}

void TrimLineEnd(char *str)
{
    ASSERT(str != NULL);

    size_t len = strlen(str);
    while (len > 0 && (str[len - 1] == '\r' || str[len - 1] == '\n')) {
        str[len - 1] = '\0';
        len--;
    }
}

bool SendAtCommandWait(const char *command,
                       const char *expectResult,
                       const char *errResult,
                       uint32_t timeout)
{
    ASSERT(command != NULL);
    ASSERT(expectResult != NULL);

    uint32_t elapsed = 0;
    char received[AT_COMMAND_MAX_LENGTH];

    ClearReceivedAtCommand();
    SendAtCommand(command);
    printf("sent at command: %s\n", command);

    while (elapsed < timeout) {
        if (!GetReceivedAtCommand(received, 200)) {
            elapsed += 200;
            continue;
        }
        printf("received:%s", received);

        char trimmed[AT_COMMAND_MAX_LENGTH];
        strncpy(trimmed, received, sizeof(trimmed) - 1);
        trimmed[sizeof(trimmed) - 1] = '\0';
        TrimLineEnd(trimmed);

        if (trimmed[0] == '\0') {
            continue;
        }

        if (strcmp(trimmed, expectResult) == 0) {
            return true;
        }

        if (errResult != NULL && strcmp(trimmed, errResult) == 0) {
            return false;
        }
    }

    return false;
}


int32_t AtCommandCheckConnection(void)
{
    char line[64];
    uint32_t length = 0;
    uint32_t startTick;
    uint32_t elapsed;
    uint32_t used;
    uint32_t quietTick;
    uint32_t now;
    uint8_t byte;
    bool overflow = false;
    bool wasOn;
    bool hasData;
    int32_t result = -1;
    int32_t okMatch;
    int32_t errorMatch;
    int32_t failMatch;
    osStatus_t lockStatus = osMutexAcquire(g_atCommandMutex, 0);
    HAL_StatusTypeDef transmitStatus;
    if (lockStatus != osOK) {
        return 2;
    }
    wasOn = PowerSwitchWifiIsOn();
    if (!wasOn) {
        PowerSwitchSetWifi(true);
        osDelay(2000);
    }
    /* Drain old replies, requiring a quiet interval before this command. */
    startTick = HAL_GetTick();
    quietTick = startTick;
    do {
        hasData = HasReceivedAtCommandData();
        now = HAL_GetTick();
        if (hasData) {
            ClearReceivedAtCommand();
            quietTick = now;
        }
        if ((now - quietTick) >= 100) {
            break;
        }
        osDelay(1);
        elapsed = now - startTick;
    } while (elapsed < 200);
    if ((now - quietTick) < 100) {
        result = 2;
    } else {
        ClearReceivedAtCommand();
        transmitStatus = HAL_UART_Transmit(&huart4, (uint8_t *)"AT\r\n", 4, 100);
        startTick = HAL_GetTick();
        elapsed = 0;
        while ((transmitStatus == HAL_OK) && (elapsed < 600)) {
            __disable_irq();
            used = RingBufferGetUsedSize(&g_atCommandRingBuffer);
            if (used > 0) {
                RingBufferRead(&g_atCommandRingBuffer, &byte, 1);
            }
            __enable_irq();
            if (used > 0) {
                if (byte == '\n') {
                    line[length] = '\0';
                    TrimLineEnd(line);
                    okMatch = strcmp(line, "OK");
                    errorMatch = strcmp(line, "ERROR");
                    failMatch = strcmp(line, "FAIL");
                    /* An error reply still proves bidirectional control communication. */
                    if (!overflow && ((okMatch == 0) || (errorMatch == 0) || (failMatch == 0))) {
                        result = 0;
                        break;
                    }
                    length = 0;
                    overflow = false;
                } else if (length < sizeof(line) - 1) {
                    line[length++] = (char)byte;
                } else {
                    overflow = true;
                }
            } else {
                osDelay(1);
            }
            elapsed = HAL_GetTick() - startTick;
        }
    }
    PowerSwitchSetWifi(wasOn);
    osMutexRelease(g_atCommandMutex);
    return result;
}
