#ifndef DRV_PSRAM_H
#define DRV_PSRAM_H

#include <stdint.h>

#define PSRAM_BASE_ADDRESS 0x70000000U
#define PSRAM_SIZE_BYTES   (8U * 1024U * 1024U)
#define PSRAM_MEMORY       ((volatile uint8_t *)PSRAM_BASE_ADDRESS)

void PsramInit(void);

#endif
