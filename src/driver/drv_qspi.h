#ifndef DRV_QSPI_H
#define DRV_QSPI_H

#include "stm32h7xx_hal.h"

extern OSPI_HandleTypeDef hospi1;
extern OSPI_HandleTypeDef hospi2;

void QspiInit(void);

#endif
