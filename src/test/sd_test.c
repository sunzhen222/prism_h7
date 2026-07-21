#include "sd_test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "drv_sd.h"
#include "test_cmd.h"
#include "user_fs.h"
#include "user_memory.h"

static void SdTestFunc(int argc, char *argv[]);
static void SdPrintStatus(void);
static void SdReadTest(void);

void SdTestInit(void)
{
    RegisterTestCmd("sd:", SdTestFunc);
}

static void SdTestFunc(int argc, char *argv[])
{
    bool statusCommand = false;
    bool readCommand = false;
    bool listCommand = false;
    int compareResult;

    if (argc == 1) {
        compareResult = strcmp(argv[0], "status");
        statusCommand = compareResult == 0;
        compareResult = strcmp(argv[0], "ls");
        listCommand = compareResult == 0;
    } else if (argc == 2) {
        compareResult = strcmp(argv[0], "read");
        readCommand = compareResult == 0;
        compareResult = strcmp(argv[1], "test");
        readCommand = readCommand && (compareResult == 0);
    }

    if (statusCommand) {
        SdPrintStatus();
    } else if (readCommand) {
        SdReadTest();
    } else if (listCommand) {
        FsSdListRoot();
    } else {
        printf("usage: #sd: status | read test | ls\n");
    }
}

static void SdPrintStatus(void)
{
    bool inserted;
    bool ready;
    bool mounted;
    uint32_t blockCount;

    inserted = SdIsInserted();
    ready = SdIsReady();
    mounted = FsSdIsMounted();
    blockCount = SdBlockCount();
    printf("sd inserted=%s, ready=%s, mounted=%s, blocks=%lu\n",
           inserted ? "yes" : "no", ready ? "yes" : "no",
           mounted ? "yes" : "no", (unsigned long)blockCount);
}

static void SdReadTest(void)
{
    uint8_t *blockData;
    bool ready;
    bool readOk;

    ready = SdIsReady();
    if (!ready) {
        printf("sd read test failed: card not ready\n");
        return;
    }

    blockData = SRAM_MALLOC(SD_BLOCK_SIZE);
    readOk = SdReadBlocks(blockData, 0, 1);
    if (!readOk) {
        printf("sd read test failed\n");
        SRAM_FREE(blockData);
        return;
    }

    printf("sd block 0 first 16 bytes:");
    for (uint32_t i = 0; i < 16; i++) {
        printf(" %02x", blockData[i]);
    }
    printf("\nsd read test passed\n");
    SRAM_FREE(blockData);
}
