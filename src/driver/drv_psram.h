#ifndef DRV_PSRAM_H
#define DRV_PSRAM_H

#include <stdbool.h>
#include <stdint.h>

#define PSRAM_BASE_ADDRESS 0x70000000U
#define PSRAM_SIZE_BYTES   (8U * 1024U * 1024U)

void PsramInit(void);
bool PsramIsReady(void);

#endif
