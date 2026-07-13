#ifndef DRV_TOUCH_H
#define DRV_TOUCH_H

#include <stdbool.h>
#include <stdint.h>

#include "drv_lcd.h"

#define TOUCH_PAD_RES_X LCD_DISPLAY_WIDTH
#define TOUCH_PAD_RES_Y LCD_DISPLAY_HEIGHT

typedef void (*TouchPadIntCallbackFunc_t)(void);

typedef struct {
    bool touch;
    bool continueReading;
    uint16_t x;
    uint16_t y;
} TouchStatus_t;

void TouchInit(TouchPadIntCallbackFunc_t callback);
void TouchReset(void);
void TouchOnOff(bool on);
int32_t TouchGetStatus(TouchStatus_t *status);
void TouchPadIntHandler(void);

#endif
