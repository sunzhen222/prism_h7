
#ifndef _CAMERA_H
#define _CAMERA_H

#include "stdint.h"
#include "stdbool.h"
#include "lvgl.h"

typedef enum {
    CAMERA_MODE_PHOTO,
    CAMERA_MODE_SCANNER,
} CameraMode_t;

void CameraInit(void);
int32_t CameraCheckConnection(void);
void StartCamera(CameraMode_t mode);
void StopCamera(void);
void CameraProcess(void);
bool CameraIsWorking(void);
void CameraDrawOsd(const lv_image_dsc_t *image, int16_t x, int16_t y, uint16_t brightnessPercent);

#endif
