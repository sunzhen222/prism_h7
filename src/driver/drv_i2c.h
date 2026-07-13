#ifndef DRV_I2C_H
#define DRV_I2C_H

#include "stm32h7xx_hal.h"

extern I2C_HandleTypeDef hi2c2;
extern I2C_HandleTypeDef hi2c4;

void I2cInit(void);

#endif
