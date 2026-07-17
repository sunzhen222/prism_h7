/*
 * This external-memory allocator is derived from FreeRTOS heap_4.c.
 *
 * FreeRTOS Kernel V11.3.0
 * Copyright (C) 2021 Amazon.com, Inc. or its affiliates.
 * SPDX-License-Identifier: MIT
 */

#include "ext_heap4.h"

#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "drv_psram.h"
#include "task.h"

#define EXT_HEAP_MINIMUM_BLOCK_SIZE (g_extHeapStructSize << 1U)
#define EXT_HEAP_ALLOCATED_BIT       \
    ((size_t)1U << ((sizeof(size_t) * 8U) - 1U))
#define EXT_HEAP_BLOCK_SIZE_MASK     (~EXT_HEAP_ALLOCATED_BIT)

typedef struct ExtHeapBlockLink {
    struct ExtHeapBlockLink *nextFreeBlock;
    size_t blockSize;
} ExtHeapBlockLink_t;

static const size_t g_extHeapStructSize =
    (sizeof(ExtHeapBlockLink_t) + (portBYTE_ALIGNMENT - 1U))
    & ~(size_t)portBYTE_ALIGNMENT_MASK;

static ExtHeapBlockLink_t g_extHeapStart;
static ExtHeapBlockLink_t *g_extHeapEnd;
static size_t g_extHeapFreeBytes;
static size_t g_extHeapMinimumEverFreeBytes;

static void ExtHeapInit(void);
static void ExtHeapInsertFreeBlock(ExtHeapBlockLink_t *blockToInsert);
static size_t ExtHeapGetBlockPayloadSize(const void *p);

void *ExtHeapMalloc(size_t size)
{
    ExtHeapBlockLink_t *block;
    ExtHeapBlockLink_t *previousBlock;
    ExtHeapBlockLink_t *newBlock;
    void *result = NULL;

    configASSERT(PsramIsReady());

    if ((size == 0U) ||
            (size > (SIZE_MAX - g_extHeapStructSize))) {
        return NULL;
    }

    size += g_extHeapStructSize;
    if ((size & portBYTE_ALIGNMENT_MASK) != 0U) {
        size_t alignmentSize = portBYTE_ALIGNMENT
                               - (size & portBYTE_ALIGNMENT_MASK);

        if (size > (SIZE_MAX - alignmentSize)) {
            return NULL;
        }
        size += alignmentSize;
    }
    if ((size & EXT_HEAP_ALLOCATED_BIT) != 0U) {
        return NULL;
    }

    vTaskSuspendAll();
    {
        if (g_extHeapEnd == NULL) {
            ExtHeapInit();
        }

        if (size <= g_extHeapFreeBytes) {
            previousBlock = &g_extHeapStart;
            block = g_extHeapStart.nextFreeBlock;

            while ((block->blockSize < size) &&
                    (block->nextFreeBlock != NULL)) {
                previousBlock = block;
                block = block->nextFreeBlock;
            }

            if (block != g_extHeapEnd) {
                result = (uint8_t *)block + g_extHeapStructSize;
                previousBlock->nextFreeBlock = block->nextFreeBlock;

                if ((block->blockSize - size) >
                        EXT_HEAP_MINIMUM_BLOCK_SIZE) {
                    newBlock = (ExtHeapBlockLink_t *)
                               ((uint8_t *)block + size);
                    newBlock->blockSize = block->blockSize - size;
                    newBlock->nextFreeBlock =
                        previousBlock->nextFreeBlock;
                    previousBlock->nextFreeBlock = newBlock;
                    block->blockSize = size;
                }

                g_extHeapFreeBytes -= block->blockSize;
                if (g_extHeapFreeBytes <
                        g_extHeapMinimumEverFreeBytes) {
                    g_extHeapMinimumEverFreeBytes =
                        g_extHeapFreeBytes;
                }

                block->blockSize |= EXT_HEAP_ALLOCATED_BIT;
                block->nextFreeBlock = NULL;
            }
        }
    }
    (void)xTaskResumeAll();

    configASSERT((((uintptr_t)result) & portBYTE_ALIGNMENT_MASK) == 0U);
    return result;
}

void ExtHeapFree(void *p)
{
    ExtHeapBlockLink_t *block;
    uintptr_t address;

    if (p == NULL) {
        return;
    }

    address = (uintptr_t)p;
    configASSERT(address >=
                 (PSRAM_BASE_ADDRESS + g_extHeapStructSize));
    configASSERT(address <
                 (PSRAM_BASE_ADDRESS + PSRAM_SIZE_BYTES));

    block = (ExtHeapBlockLink_t *)
            ((uint8_t *)p - g_extHeapStructSize);
    configASSERT((block->blockSize & EXT_HEAP_ALLOCATED_BIT) != 0U);
    configASSERT(block->nextFreeBlock == NULL);

    if (((block->blockSize & EXT_HEAP_ALLOCATED_BIT) != 0U) &&
            (block->nextFreeBlock == NULL)) {
        block->blockSize &= EXT_HEAP_BLOCK_SIZE_MASK;

        vTaskSuspendAll();
        {
            g_extHeapFreeBytes += block->blockSize;
            ExtHeapInsertFreeBlock(block);
        }
        (void)xTaskResumeAll();
    }
}

void *ExtHeapRealloc(void *p, size_t size)
{
    void *result;
    size_t oldSize;
    size_t copySize;

    if (p == NULL) {
        return ExtHeapMalloc(size);
    }
    if (size == 0U) {
        ExtHeapFree(p);
        return NULL;
    }

    oldSize = ExtHeapGetBlockPayloadSize(p);
    if (size <= oldSize) {
        return p;
    }

    result = ExtHeapMalloc(size);
    if (result == NULL) {
        return NULL;
    }

    copySize = (oldSize < size) ? oldSize : size;
    memcpy(result, p, copySize);
    ExtHeapFree(p);
    return result;
}

size_t ExtHeapGetFreeSize(void)
{
    return g_extHeapFreeBytes;
}

size_t ExtHeapGetMinimumEverFreeSize(void)
{
    return g_extHeapMinimumEverFreeBytes;
}

static void ExtHeapInit(void)
{
    ExtHeapBlockLink_t *firstFreeBlock;
    uintptr_t startAddress = PSRAM_BASE_ADDRESS;
    uintptr_t endAddress;
    size_t totalHeapSize = PSRAM_SIZE_BYTES;

    if ((startAddress & portBYTE_ALIGNMENT_MASK) != 0U) {
        uintptr_t alignedAddress =
            (startAddress + portBYTE_ALIGNMENT - 1U)
            & ~(uintptr_t)portBYTE_ALIGNMENT_MASK;

        totalHeapSize -= alignedAddress - startAddress;
        startAddress = alignedAddress;
    }

    g_extHeapStart.nextFreeBlock =
        (ExtHeapBlockLink_t *)startAddress;
    g_extHeapStart.blockSize = 0U;

    endAddress = startAddress + totalHeapSize - g_extHeapStructSize;
    endAddress &= ~(uintptr_t)portBYTE_ALIGNMENT_MASK;
    g_extHeapEnd = (ExtHeapBlockLink_t *)endAddress;
    g_extHeapEnd->blockSize = 0U;
    g_extHeapEnd->nextFreeBlock = NULL;

    firstFreeBlock = (ExtHeapBlockLink_t *)startAddress;
    firstFreeBlock->blockSize = endAddress - startAddress;
    firstFreeBlock->nextFreeBlock = g_extHeapEnd;

    g_extHeapFreeBytes = firstFreeBlock->blockSize;
    g_extHeapMinimumEverFreeBytes = firstFreeBlock->blockSize;
}

static void ExtHeapInsertFreeBlock(ExtHeapBlockLink_t *blockToInsert)
{
    ExtHeapBlockLink_t *iterator;
    uint8_t *blockEnd;

    for (iterator = &g_extHeapStart;
            (iterator->nextFreeBlock != NULL) &&
            (iterator->nextFreeBlock < blockToInsert);
            iterator = iterator->nextFreeBlock) {
    }

    blockEnd = (uint8_t *)iterator + iterator->blockSize;
    if ((iterator != &g_extHeapStart) &&
            (blockEnd == (uint8_t *)blockToInsert)) {
        iterator->blockSize += blockToInsert->blockSize;
        blockToInsert = iterator;
    }

    blockEnd = (uint8_t *)blockToInsert + blockToInsert->blockSize;
    if (blockEnd == (uint8_t *)iterator->nextFreeBlock) {
        if (iterator->nextFreeBlock != g_extHeapEnd) {
            blockToInsert->blockSize +=
                iterator->nextFreeBlock->blockSize;
            blockToInsert->nextFreeBlock =
                iterator->nextFreeBlock->nextFreeBlock;
        } else {
            blockToInsert->nextFreeBlock = g_extHeapEnd;
        }
    } else {
        blockToInsert->nextFreeBlock = iterator->nextFreeBlock;
    }

    if (iterator != blockToInsert) {
        iterator->nextFreeBlock = blockToInsert;
    }
}

static size_t ExtHeapGetBlockPayloadSize(const void *p)
{
    const ExtHeapBlockLink_t *block;
    uintptr_t address = (uintptr_t)p;

    configASSERT(address >=
                 (PSRAM_BASE_ADDRESS + g_extHeapStructSize));
    configASSERT(address <
                 (PSRAM_BASE_ADDRESS + PSRAM_SIZE_BYTES));

    block = (const ExtHeapBlockLink_t *)
            ((const uint8_t *)p - g_extHeapStructSize);
    configASSERT((block->blockSize & EXT_HEAP_ALLOCATED_BIT) != 0U);
    return (block->blockSize & EXT_HEAP_BLOCK_SIZE_MASK)
           - g_extHeapStructSize;
}
