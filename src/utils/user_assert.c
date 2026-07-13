#include "user_assert.h"
#include "stdio.h"
#include "stm32h7xx_hal.h"

void ShowAssert(const char *file, uint32_t line)
{
    printf("assert,file=%s,line=%lu\n", file, (unsigned long)line);
    NVIC_SystemReset();

    for (;;) {
    }
}

void assert_failed(uint8_t *file, uint32_t line)
{
    ShowAssert((char *)file, line);
}
