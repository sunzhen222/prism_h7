#include "cmd_task.h"

#include <stdio.h>

#include "cmsis_os2.h"
#include "stm32h7xx_hal.h"
#include "test_cmd.h"
#include "user_assert.h"

#define TEST_CMD_BUFFER_SIZE       256U
#define TEST_CMD_QUEUE_DEPTH       4U
#define TEST_CMD_RX_TIMEOUT_MS     200U

typedef struct {
    char data[TEST_CMD_BUFFER_SIZE];
} TestCmdFrame_t;

static void CmdTask(void *argument);

static uint8_t g_testCmdRcvBuffer[TEST_CMD_BUFFER_SIZE];
static uint16_t g_testCmdRcvCount;
static uint32_t g_testCmdLastRxTick;
static osMessageQueueId_t g_cmdQueueId;
static osThreadId_t g_cmdTaskId;

void CreateCmdTask(void)
{
    const osThreadAttr_t cmdTaskAttributes = {
        .name = "CmdTask",
        .priority = osPriorityAboveNormal,
        .stack_size = 2048,
    };

    g_cmdQueueId = osMessageQueueNew(TEST_CMD_QUEUE_DEPTH,
                                     sizeof(TestCmdFrame_t), NULL);
    ASSERT(g_cmdQueueId != NULL);

    g_cmdTaskId = osThreadNew(CmdTask, NULL, &cmdTaskAttributes);
    ASSERT(g_cmdTaskId != NULL);
}

void TestCmdRcvByte(uint8_t byte)
{
    uint32_t tick = HAL_GetTick();

    if (g_cmdQueueId == NULL) {
        return;
    }

    if ((g_testCmdRcvCount != 0U) &&
            ((tick - g_testCmdLastRxTick) > TEST_CMD_RX_TIMEOUT_MS)) {
        g_testCmdRcvCount = 0U;
    }
    g_testCmdLastRxTick = tick;

    if (g_testCmdRcvCount == 0U) {
        if (byte == '#') {
            g_testCmdRcvBuffer[0] = byte;
            g_testCmdRcvCount = 1U;
        }
        return;
    }

    if ((byte == '\n') || (byte == '#')) {
        if ((g_testCmdRcvCount > 1U) &&
                (g_testCmdRcvBuffer[g_testCmdRcvCount - 1U] == '\r')) {
            g_testCmdRcvCount--;
        }
        g_testCmdRcvBuffer[g_testCmdRcvCount] = '\0';
        osMessageQueuePut(g_cmdQueueId, g_testCmdRcvBuffer, 0U, 0U);
        g_testCmdRcvCount = 0U;
    } else if (g_testCmdRcvCount >= (TEST_CMD_BUFFER_SIZE - 1U)) {
        g_testCmdRcvCount = 0U;
    } else {
        g_testCmdRcvBuffer[g_testCmdRcvCount++] = byte;
    }
}

void TestCmdResetReceiver(void)
{
    g_testCmdRcvCount = 0;
    g_testCmdLastRxTick = 0;
}

static void CmdTask(void *argument)
{
    TestCmdFrame_t frame;

    (void)argument;

    for (;;) {
        if (osMessageQueueGet(g_cmdQueueId, &frame, NULL, osWaitForever) !=
                osOK) {
            continue;
        }

        if (!CompareAndRunTestCmd(&frame.data[1])) {
            printf("unknown command: %s\n", &frame.data[1]);
        }
    }
}
