#include "test_cmd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "cmsis_os2.h"
#include "lvgl.h"
#include "rtos_expand.h"
#include "stm32h7xx_hal.h"
#include "task.h"
#include "user_memory.h"
#include "user_utils.h"
#include "mqtt.h"
#include "rust_base64.h"

#define CMD_MAX_ARGC             16U
#define CMD_ARGUMENT_BUFFER_SIZE 256U

typedef struct {
    const char *cmdString;
    TestCmdFunc_t func;
} TestCmdItem_t;

typedef struct TestCmdNode {
    TestCmdItem_t testItem;
    struct TestCmdNode *next;
} TestCmdNode_t;

static bool CompareToTestItem(const char *inputString,
                              const TestCmdItem_t *item);
static void HelpFunc(int argc, char *argv[]);
static void TestFunc(int argc, char *argv[]);
static void RustBase64Func(int argc, char *argv[]);
static void AllTaskInfoFunc(int argc, char *argv[]);
static void ClrCpuPercentFunc(int argc, char *argv[]);
static void HeapInfoFunc(int argc, char *argv[]);
static void GetTickFunc(int argc, char *argv[]);
static void HardFaultFunc(int argc, char *argv[]);
static void RebootFunc(int argc, char *argv[]);
static void ReadFunc(int argc, char *argv[]);
static void GetMqttAuthFunc(int argc, char *argv[]);

static const TestCmdItem_t g_testCmdTable[] = {
    {"help",                HelpFunc                    },
    {"test",                TestFunc                    },
    {"rust base64:",         RustBase64Func              },
    {"all task info",       AllTaskInfoFunc             },
    {"clr cpu per",         ClrCpuPercentFunc           },
    {"heap info",           HeapInfoFunc                },
    {"get tick",            GetTickFunc                 },
    {"hardfault",           HardFaultFunc               },
    {"reboot",              RebootFunc                  },
    {"read:",               ReadFunc                    },
    {"get_mqtt_auth",       GetMqttAuthFunc         },
};

static TestCmdNode_t g_testCmdListHead;

void RegisterTestCmd(const char *cmdString, TestCmdFunc_t func)
{
    TestCmdNode_t *node;
    TestCmdNode_t *lastNode;

    if ((cmdString == NULL) || (func == NULL)) {
        return;
    }

    node = &g_testCmdListHead;
    if (node->testItem.cmdString == NULL) {
        node->testItem.cmdString = cmdString;
        node->testItem.func = func;
        return;
    }

    lastNode = node;
    while (node != NULL) {
        lastNode = node;
        node = node->next;
    }

    node = SRAM_MALLOC(sizeof(TestCmdNode_t));
    memset(node, 0, sizeof(TestCmdNode_t));
    node->testItem.cmdString = cmdString;
    node->testItem.func = func;
    lastNode->next = node;
}

bool CompareAndRunTestCmd(const char *inputString)
{
    TestCmdNode_t *node;

    if (inputString == NULL) {
        return false;
    }

    for (size_t i = 0; i < (sizeof(g_testCmdTable) /
                            sizeof(g_testCmdTable[0])); i++) {
        if (CompareToTestItem(inputString, &g_testCmdTable[i])) {
            return true;
        }
    }

    node = &g_testCmdListHead;
    while ((node != NULL) && (node->testItem.cmdString != NULL)) {
        if (CompareToTestItem(inputString, &node->testItem)) {
            return true;
        }
        node = node->next;
    }

    return false;
}

static bool CompareToTestItem(const char *inputString,
                              const TestCmdItem_t *item)
{
    const char *separator;
    size_t prefixLength;
    size_t argumentLength;
    char argumentBuffer[CMD_ARGUMENT_BUFFER_SIZE];
    char *argv[CMD_MAX_ARGC];
    unsigned int argc = 0U;
    char *cursor;

    if ((item == NULL) || (item->cmdString == NULL) ||
            (item->func == NULL)) {
        return false;
    }

    separator = strchr(item->cmdString, ':');
    if (separator == NULL) {
        if (strcmp(inputString, item->cmdString) != 0) {
            return false;
        }
        item->func(0, NULL);
        return true;
    }

    prefixLength = (size_t)(separator - item->cmdString) + 1U;
    if (strncmp(inputString, item->cmdString, prefixLength) != 0) {
        return false;
    }

    inputString += prefixLength;
    argumentLength = strlen(inputString);
    if (argumentLength >= sizeof(argumentBuffer)) {
        return false;
    }
    memcpy(argumentBuffer, inputString, argumentLength + 1U);

    cursor = argumentBuffer;
    while (*cursor != '\0') {
        while ((*cursor == ' ') || (*cursor == '\t')) {
            cursor++;
        }
        if (*cursor == '\0') {
            break;
        }
        if (argc >= CMD_MAX_ARGC) {
            break;
        }

        argv[argc++] = cursor;
        while ((*cursor != '\0') && (*cursor != ' ') &&
                (*cursor != '\t')) {
            cursor++;
        }
        if (*cursor != '\0') {
            *cursor++ = '\0';
        }
    }

    item->func((int)argc, argv);
    return true;
}

static void HelpFunc(int argc, char *argv[])
{
    TestCmdNode_t *node;

    (void)argc;
    (void)argv;

    printf("commands (prefix with #):\n");
    for (size_t i = 0; i < (sizeof(g_testCmdTable) /
                            sizeof(g_testCmdTable[0])); i++) {
        printf("  %s\n", g_testCmdTable[i].cmdString);
    }

    node = &g_testCmdListHead;
    while ((node != NULL) && (node->testItem.cmdString != NULL)) {
        printf("  %s\n", node->testItem.cmdString);
        node = node->next;
    }
}

static void TestFunc(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    printf("test!!\n");
}

static void RustBase64Func(int argc, char *argv[])
{
    uint8_t encoded[((CMD_ARGUMENT_BUFFER_SIZE + 2) / 3) * 4];
    size_t inputLength;
    intptr_t result;

    if (argc != 1) {
        printf("usage: rust base64: <string without spaces>\n");
        return;
    }
    inputLength = strlen(argv[0]);
    result = RustBase64Encode((const uint8_t *)argv[0], inputLength, encoded, sizeof(encoded));
    if (result < 0) {
        printf("rust base64 encode failed: %ld\n", (long)result);
        return;
    }
    printf("%.*s\n", (int)result, (const char *)encoded);
}

static void AllTaskInfoFunc(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    PrintTasksStatus();
}

static void ClrCpuPercentFunc(int argc, char *argv[])
{
    UNUSED(argc);
    UNUSED(argv);
    printf("clear cpu percent to 0\n");
    ClrRunTimeStats();
}

static void HeapInfoFunc(int argc, char *argv[])
{
    lv_mem_monitor_t monitor;
    size_t usedSize;

    UNUSED(argc);
    UNUSED(argv);

    PrintHeapInfo();

    lv_mem_monitor(&monitor);
    usedSize = monitor.total_size - monitor.free_size;
    printf("lvgl heap info:\n");
    printf("total heap size = %lu\n", (unsigned long)monitor.total_size);
    printf("used heap size = %lu\n", (unsigned long)usedSize);
    printf("free heap size = %lu\n", (unsigned long)monitor.free_size);
    printf("biggest free block size = %lu\n",
           (unsigned long)monitor.free_biggest_size);
    printf("used percent = %u%%\n", monitor.used_pct);
    printf("fragment percent = %u%%\n", monitor.frag_pct);
}

static void GetTickFunc(int argc, char *argv[])
{
    uint32_t remainingSeconds;
    uint32_t days;
    uint32_t hours;
    uint32_t minutes;
    uint32_t seconds;
    uint32_t tick;

    (void)argc;
    (void)argv;

    tick = osKernelGetTickCount();
    remainingSeconds = tick / 1000U;
    days = remainingSeconds / 86400U;
    remainingSeconds %= 86400U;
    hours = remainingSeconds / 3600U;
    remainingSeconds %= 3600U;
    minutes = remainingSeconds / 60U;
    seconds = remainingSeconds % 60U;

    printf("os tick=%lu\n", (unsigned long)tick);
    printf("sys start for %ludays %luhours %luminutes %luseconds\n",
           (unsigned long)days, (unsigned long)hours,
           (unsigned long)minutes, (unsigned long)seconds);
}

static void RebootFunc(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    NVIC_SystemReset();
}

static void HardFaultFunc(int argc, char *argv[])
{
    volatile uint32_t *pointer = (volatile uint32_t *)0xA0000000;

    (void)argc;
    (void)argv;

    printf("trigger hardfault by writing invalid pointer\n");
    *pointer = 0x12345678U;
    __DSB();
}

static void ReadFunc(int argc, char *argv[])
{
    char *addressEnd;
    char *lengthEnd;
    unsigned long address;
    unsigned long length;

    if (argc != 2) {
        printf("usage: read:<hex address> <hex length>\n");
        return;
    }

    address = strtoul(argv[0], &addressEnd, 16);
    length = strtoul(argv[1], &lengthEnd, 10);
    if ((addressEnd == argv[0]) || (*addressEnd != '\0') ||
            (lengthEnd == argv[1]) || (*lengthEnd != '\0') ||
            (length > UINT16_MAX)) {
        printf("read: invalid argument\n");
        return;
    }

    PrintArray("read", (const void *)(uintptr_t)address, (uint16_t)length);
}

static void GetMqttAuthFunc(int argc, char *argv[])
{
    char auth[96];

    UNUSED(argc);
    UNUSED(argv);

    BuildMqttAuthString(auth, sizeof(auth));
    printf("%s\n", auth);
}
