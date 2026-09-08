#ifndef LV_PORT_DISP_H
#define LV_PORT_DISP_H

#include "lvgl.h"

void lv_port_disp_init(void);
void SimulatorDisplaySaveScreenshot(void);
void disp_enable_update(void);
void disp_disable_update(void);

#endif
