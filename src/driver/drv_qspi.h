#ifndef DRV_QSPI_H
#define DRV_QSPI_H

#include <stdbool.h>

#include "stm32h7xx_hal.h"

extern OSPI_HandleTypeDef hospi1;
extern OSPI_HandleTypeDef hospi2;

bool QspiInit(OSPI_HandleTypeDef *ospi, OCTOSPI_TypeDef *instance,
              const OSPI_InitTypeDef *config);

#endif
