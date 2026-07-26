#include "sd_test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "drv_sd.h"
#include "stm32h7xx_hal.h"
#include "test_cmd.h"
#include "user_fs.h"
#include "user_memory.h"

#define SD_READ_PERF_CHUNK_BLOCKS 32
#define SD_READ_PERF_TOTAL_BLOCKS (16 * 1024)

__attribute__((section(".axi_ram"), aligned(32)))
static uint8_t g_sdReadPerfBuffer[SD_READ_PERF_CHUNK_BLOCKS * SD_BLOCK_SIZE];

static void SdTestFunc(int argc, char *argv[]);
static void SdPrintStatus(void);
static void SdReadTest(void);
static void SdReadPerfTest(void);

void SdTestInit(void)
{
    RegisterTestCmd("sd:", SdTestFunc);
}

static void SdTestFunc(int argc, char *argv[])
{
    bool statusCommand = false;
    bool readCommand = false;
    bool readPerfCommand = false;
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

        compareResult = strcmp(argv[0], "read");
        readPerfCommand = compareResult == 0;
        compareResult = strcmp(argv[1], "perf");
        readPerfCommand = readPerfCommand && (compareResult == 0);
    }

    if (statusCommand) {
        SdPrintStatus();
    } else if (readCommand) {
        SdReadTest();
    } else if (readPerfCommand) {
        SdReadPerfTest();
    } else if (listCommand) {
        FsSdListRoot();
    } else {
        printf("usage: #sd: status | read test | read perf | ls\n");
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

static void SdReadPerfTest(void)
{
    uint32_t blockAddress;
    uint32_t blockCount;
    uint32_t cardBlockCount;
    uint32_t currentBlockCount;
    uint32_t elapsed;
    uint32_t speedKib;
    uint32_t startTick;
    uint32_t totalKib;
    bool readOk;
    bool ready;

    ready = SdIsReady();
    if (!ready) {
        printf("sd read perf failed: card not ready\n");
        return;
    }

    cardBlockCount = SdBlockCount();
    blockCount = SD_READ_PERF_TOTAL_BLOCKS;
    if (blockCount > cardBlockCount) {
        blockCount = cardBlockCount;
    }
    if (blockCount == 0) {
        printf("sd read perf failed: card capacity invalid\n");
        return;
    }
    printf("sd read perf begin: blocks=%lu chunk=%u\n", (unsigned long)blockCount, SD_READ_PERF_CHUNK_BLOCKS);
    startTick = HAL_GetTick();
    for (blockAddress = 0; blockAddress < blockCount; blockAddress += currentBlockCount) {
        currentBlockCount = blockCount - blockAddress;
        if (currentBlockCount > SD_READ_PERF_CHUNK_BLOCKS) {
            currentBlockCount = SD_READ_PERF_CHUNK_BLOCKS;
        }
        readOk = SdReadBlocks(g_sdReadPerfBuffer, blockAddress, currentBlockCount);
        if (!readOk) {
            elapsed = HAL_GetTick() - startTick;
            printf("sd read perf failed: block=%lu elapsed_ms=%lu\n", (unsigned long)blockAddress, (unsigned long)elapsed);
            return;
        }
    }
    elapsed = HAL_GetTick() - startTick;
    totalKib = (blockCount * SD_BLOCK_SIZE) / 1024;
    if (elapsed == 0) {
        speedKib = 0;
    } else {
        speedKib = (uint32_t)(((uint64_t)totalKib * 1000) / elapsed);
    }
    printf("sd read perf passed: size_kib=%lu elapsed_ms=%lu speed_kib_s=%lu\n", (unsigned long)totalKib, (unsigned long)elapsed, (unsigned long)speedKib);
}
