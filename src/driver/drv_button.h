#ifndef DRV_BUTTON_H
#define DRV_BUTTON_H

#include <stdbool.h>

typedef void (*ButtonEventCallbackFunc_t)(void);

typedef enum {
    BUTTON_EVENT_SHORT_PRESS = 0,
    BUTTON_EVENT_LONG_PRESS,
    BUTTON_EVENT_RELEASE,
} ButtonEventType_t;

void ButtonInit(void);
void RegisterButtonEvent(ButtonEventType_t event,
                         ButtonEventCallbackFunc_t callback);
void ButtonIntHandler(void);
bool ButtonPress(void);

#endif
