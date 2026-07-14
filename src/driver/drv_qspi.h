#ifndef DRV_QSPI_H
#define DRV_QSPI_H

#include <stdint.h>

#include "stm32h7xx_hal.h"

#define PSRAM_BASE_ADDRESS 0x70000000U
#define PSRAM_SIZE_BYTES   (8U * 1024U * 1024U)
#define PSRAM_MEMORY       ((volatile uint8_t *)PSRAM_BASE_ADDRESS)

extern OSPI_HandleTypeDef hospi1;
extern OSPI_HandleTypeDef hospi2;

void QspiInit(void);

#endif
