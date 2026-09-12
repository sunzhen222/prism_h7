#ifndef DRV_DCMI_H
#define DRV_DCMI_H

#include <stdbool.h>
#include <stdint.h>

#include "stm32h7xx_hal.h"

#define DCMI_FRAME_WIDTH  320U
#define DCMI_FRAME_HEIGHT 480U

extern DCMI_HandleTypeDef hdcmi;

void DcmiInit(void);
bool DcmiCaptureFrame(void *frameBuffer, uint32_t timeoutMs);
void DcmiStartCapture(void *frameBuffer);
void WaitDcmiCaptureDone(uint32_t timeoutMs);
void DcmiDmaIrqHandler(void);
void DcmiIrqHandler(void);

#endif
