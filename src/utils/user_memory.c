#include "user_memory.h"

#include "FreeRTOS.h"

void *SramMalloc(size_t size)
{
    return pvPortMalloc(size);
}

void SramFree(void *pointer)
{
    if (pointer != NULL) {
        vPortFree(pointer);
    }
}
