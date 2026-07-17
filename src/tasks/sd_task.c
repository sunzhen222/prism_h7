#include "sd_task.h"

#include <stdio.h>
#include <string.h>

#include "cmsis_os2.h"
#include "drv_sd.h"
#include "test_cmd.h"
#include "user_assert.h"
#include "user_fs.h"
#include "user_memory.h"

#define SD_MONITOR_PERIOD_MS  100U
#define SD_DEBOUNCE_PERIOD_MS 50U

static void SdTask(void *argument);
static void SdTestFunc(int argc, char *argv[]);
static void SdPrintStatus(void);
static void SdReadTest(void);

static osThreadId_t g_sdTaskId;

void CreateSdTask(void)
{
    const osThreadAttr_t sdTaskAttributes = {
        .name = "SdTask",
        .priority = osPriorityNormal,
        .stack_size = 2048,
    };

    RegisterTestCmd("sd:", SdTestFunc);

    g_sdTaskId = osThreadNew(SdTask, NULL, &sdTaskAttributes);
    ASSERT(g_sdTaskId != NULL);
}

static void SdTask(void *argument)
{
    bool lastInserted = SdIsInserted();

    (void)argument;

    for (;;) {
        bool inserted = SdIsInserted();

        if (inserted != lastInserted) {
            osDelay(SD_DEBOUNCE_PERIOD_MS);
            inserted = SdIsInserted();
            if (inserted != lastInserted) {
                if (inserted) {
                    printf("sd card inserted\n");
                    if (SdCardInitialize()) {
                        (void)FsSdMount();
                    } else {
                        printf("sd card init failed after insertion\n");
                    }
                } else {
                    FsSdUnmount();
                    SdCardDeinit();
                    printf("sd card removed\n");
                }
                lastInserted = inserted;
            }
        }

        osDelay(SD_MONITOR_PERIOD_MS);
    }
}

static void SdTestFunc(int argc, char *argv[])
{
    if ((argc == 1) && (strcmp(argv[0], "status") == 0)) {
        SdPrintStatus();
    } else if ((argc == 2) && (strcmp(argv[0], "read") == 0) &&
               (strcmp(argv[1], "test") == 0)) {
        SdReadTest();
    } else if ((argc == 1) && (strcmp(argv[0], "ls") == 0)) {
        (void)FsSdListRoot();
    } else {
        printf("usage: #sd: status | read test | ls\n");
    }
}

static void SdPrintStatus(void)
{
    printf("sd inserted=%s, ready=%s, mounted=%s, blocks=%lu\n",
           SdIsInserted() ? "yes" : "no",
           SdIsReady() ? "yes" : "no",
           FsSdIsMounted() ? "yes" : "no",
           (unsigned long)SdBlockCount());
}

static void SdReadTest(void)
{
    uint8_t *blockData;

    if (!SdIsReady()) {
        printf("sd read test failed: card not ready\n");
        return;
    }

    blockData = SRAM_MALLOC(SD_BLOCK_SIZE);
    if (!SdReadBlocks(blockData, 0U, 1U)) {
        printf("sd read test failed\n");
        SRAM_FREE(blockData);
        return;
    }

    printf("sd block 0 first 16 bytes:");
    for (uint32_t i = 0U; i < 16U; i++) {
        printf(" %02x", blockData[i]);
    }
    printf("\nsd read test passed\n");
    SRAM_FREE(blockData);
}
