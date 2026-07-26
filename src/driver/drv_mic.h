#ifndef DRV_MIC_H
#define DRV_MIC_H

#include <stdbool.h>
#include <stdint.h>

void MicInit(void);
bool MicCapture(int16_t *samples, uint32_t sampleCount, uint32_t timeoutMs);
bool MicStartStream(int16_t *samples, uint32_t sampleCount);
bool MicWaitStream(uint32_t timeoutMs, uint32_t *sampleOffset, uint32_t *sampleCount);
bool MicStopStream(void);
uint32_t MicGetClockFreq(void);
uint32_t MicGetSampleRate(void);
uint32_t MicGetLastError(void);

#endif
