#ifndef DRV_I2S_H
#define DRV_I2S_H

#include <stdbool.h>
#include <stdint.h>

#include "stm32h7xx_hal.h"

extern I2S_HandleTypeDef hi2s2;

void I2sInit(void);
bool I2sSetAudioFreq(uint32_t audioFreq);
void I2sPrepareDmaBuffer(const int16_t *samples, uint16_t sampleCount);
bool I2sStartDma(const int16_t *samples, uint16_t sampleCount);
bool I2sPauseDma(void);
bool I2sResumeDma(void);
bool I2sWaitDma(uint32_t timeout, uint32_t *freeHalf);
bool I2sStopDma(void);
void I2sDmaIrqHandler(void);

#endif
