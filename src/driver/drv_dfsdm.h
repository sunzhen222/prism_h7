#ifndef DRV_DFSDM_H
#define DRV_DFSDM_H

#include <stdbool.h>
#include <stdint.h>

#include "stm32h7xx_hal.h"

extern DFSDM_Channel_HandleTypeDef hdfsdm1_channel2;

void DfsdmInit(void);
bool DfsdmCapture(int16_t *samples, uint32_t sampleCount, uint32_t timeoutMs);
bool DfsdmStartStream(int16_t *samples, uint32_t sampleCount);
bool DfsdmWaitStream(uint32_t timeoutMs, uint32_t *sampleOffset, uint32_t *sampleCount);
bool DfsdmStopStream(void);
uint32_t DfsdmGetClockFreq(void);
uint32_t DfsdmGetSampleRate(void);
uint32_t DfsdmGetLastError(void);
void DfsdmDmaIrqHandler(void);

#endif
