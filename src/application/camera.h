
#ifndef _CAMERA_H
#define _CAMERA_H

#include "stdint.h"
#include "stdbool.h"

void CameraInit(void);
void StartCamera(void);
void StopCamera(void);
void CameraProcess(void);
bool CameraIsWorking(void);

#endif
