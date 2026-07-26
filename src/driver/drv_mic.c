#include "drv_mic.h"

#include "drv_dfsdm.h"

void MicInit(void)
{
    DfsdmInit();
}

bool MicCapture(int16_t *samples, uint32_t sampleCount, uint32_t timeoutMs)
{
    return DfsdmCapture(samples, sampleCount, timeoutMs);
}

uint32_t MicGetClockFreq(void)
{
    return DfsdmGetClockFreq();
}

uint32_t MicGetSampleRate(void)
{
    return DfsdmGetSampleRate();
}

uint32_t MicGetLastError(void)
{
    return DfsdmGetLastError();
}
