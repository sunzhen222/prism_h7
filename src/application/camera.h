
#ifndef _CAMERA_H
#define _CAMERA_H

#include "stdint.h"
#include "stdbool.h"
#include "lvgl.h"

void CameraInit(void);
void StartCamera(void);
void StopCamera(void);
void CameraProcess(void);
bool CameraIsWorking(void);
void CameraDrawOsd(const lv_image_dsc_t *image, int16_t x, int16_t y, uint16_t brightnessPercent);

#endif
