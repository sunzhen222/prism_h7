#ifndef DRV_DCMI_H
#define DRV_DCMI_H

#include <stdbool.h>
#include <stdint.h>

#include "stm32h7xx_hal.h"

#define DCMI_FRAME_WIDTH  320U
#define DCMI_FRAME_HEIGHT 480U

extern DCMI_HandleTypeDef hdcmi;

void DcmiInit(void);
bool DcmiCaptureSnapshot(void *frameBuffer, uint32_t timeoutMs);
uint32_t DcmiGetFrameCount(void);
uint32_t DcmiGetErrorCount(void);
uint32_t DcmiGetLastError(void);
void DcmiDmaIrqHandler(void);
void DcmiIrqHandler(void);

#endif
