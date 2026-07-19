#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "drv_psram.h"

typedef uint32_t MemoryWord_t __attribute__((__may_alias__));

void *__real_memcpy(void *destination, const void *source, size_t size);
void *__real_memmove(void *destination, const void *source, size_t size);
void *__real_memset(void *destination, int value, size_t size);

static bool MemoryRangeTouchesPsram(const void *pointer, size_t size);
static void PsramCopyForward(void *destination, const void *source,
                             size_t size);
static void PsramCopyBackward(void *destination, const void *source,
                              size_t size);
static void PsramSet(void *destination, uint8_t value, size_t size);

void *__wrap_memcpy(void *destination, const void *source, size_t size)
{
    if (!MemoryRangeTouchesPsram(destination, size) &&
            !MemoryRangeTouchesPsram(source, size)) {
        return __real_memcpy(destination, source, size);
    }

    if ((destination != source) && (size != 0)) {
        PsramCopyForward(destination, source, size);
    }
    return destination;
}

void *__wrap_memmove(void *destination, const void *source, size_t size)
{
    uintptr_t destinationAddress;
    uintptr_t sourceAddress;

    if (!MemoryRangeTouchesPsram(destination, size) &&
            !MemoryRangeTouchesPsram(source, size)) {
        return __real_memmove(destination, source, size);
    }

    if ((destination == source) || (size == 0)) {
        return destination;
    }

    destinationAddress = (uintptr_t)destination;
    sourceAddress = (uintptr_t)source;
    if ((destinationAddress < sourceAddress) ||
            ((destinationAddress - sourceAddress) >= size)) {
        PsramCopyForward(destination, source, size);
    } else {
        PsramCopyBackward(destination, source, size);
    }
    return destination;
}

void *__wrap_memset(void *destination, int value, size_t size)
{
    if (!MemoryRangeTouchesPsram(destination, size)) {
        return __real_memset(destination, value, size);
    }

    PsramSet(destination, (uint8_t)value, size);
    return destination;
}

static bool MemoryRangeTouchesPsram(const void *pointer, size_t size)
{
    uintptr_t address = (uintptr_t)pointer;
    const uintptr_t psramStartAddress = PSRAM_BASE_ADDRESS;
    const uintptr_t psramEndAddress = PSRAM_BASE_ADDRESS + PSRAM_SIZE_BYTES;

    if ((size == 0) || (address >= psramEndAddress)) {
        return false;
    }
    if (address >= psramStartAddress) {
        return true;
    }
    return size > (size_t)(psramStartAddress - address);
}

static void PsramCopyForward(void *destination, const void *source,
                             size_t size)
{
    volatile uint8_t *destinationBytes = (volatile uint8_t *)destination;
    const volatile uint8_t *sourceBytes =
        (const volatile uint8_t *)source;
    const uintptr_t wordAlignmentMask = sizeof(MemoryWord_t) - 1;

    if ((((uintptr_t)destinationBytes ^ (uintptr_t)sourceBytes) &
            wordAlignmentMask) == 0) {
        while ((size != 0) &&
                (((uintptr_t)destinationBytes & wordAlignmentMask) != 0)) {
            *destinationBytes++ = *sourceBytes++;
            size--;
        }

        while (size >= sizeof(MemoryWord_t)) {
            *(volatile MemoryWord_t *)destinationBytes =
                *(const volatile MemoryWord_t *)sourceBytes;
            destinationBytes += sizeof(MemoryWord_t);
            sourceBytes += sizeof(MemoryWord_t);
            size -= sizeof(MemoryWord_t);
        }
    }

    while (size != 0) {
        *destinationBytes++ = *sourceBytes++;
        size--;
    }
}

static void PsramCopyBackward(void *destination, const void *source,
                              size_t size)
{
    volatile uint8_t *destinationBytes =
        (volatile uint8_t *)destination + size;
    const volatile uint8_t *sourceBytes =
        (const volatile uint8_t *)source + size;
    const uintptr_t wordAlignmentMask = sizeof(MemoryWord_t) - 1;

    if ((((uintptr_t)destinationBytes ^ (uintptr_t)sourceBytes) &
            wordAlignmentMask) == 0) {
        while ((size != 0) &&
                (((uintptr_t)destinationBytes & wordAlignmentMask) != 0)) {
            destinationBytes--;
            sourceBytes--;
            *destinationBytes = *sourceBytes;
            size--;
        }

        while (size >= sizeof(MemoryWord_t)) {
            destinationBytes -= sizeof(MemoryWord_t);
            sourceBytes -= sizeof(MemoryWord_t);
            *(volatile MemoryWord_t *)destinationBytes =
                *(const volatile MemoryWord_t *)sourceBytes;
            size -= sizeof(MemoryWord_t);
        }
    }

    while (size != 0) {
        destinationBytes--;
        sourceBytes--;
        *destinationBytes = *sourceBytes;
        size--;
    }
}

static void PsramSet(void *destination, uint8_t value, size_t size)
{
    volatile uint8_t *destinationBytes = (volatile uint8_t *)destination;
    const uintptr_t wordAlignmentMask = sizeof(MemoryWord_t) - 1;
    const MemoryWord_t fillWord = (MemoryWord_t)value * 0x01010101;

    while ((size != 0) &&
            (((uintptr_t)destinationBytes & wordAlignmentMask) != 0)) {
        *destinationBytes++ = value;
        size--;
    }

    while (size >= sizeof(MemoryWord_t)) {
        *(volatile MemoryWord_t *)destinationBytes = fillWord;
        destinationBytes += sizeof(MemoryWord_t);
        size -= sizeof(MemoryWord_t);
    }

    while (size != 0) {
        *destinationBytes++ = value;
        size--;
    }
}
