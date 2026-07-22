#ifndef SIMULATOR_USER_MSG_H
#define SIMULATOR_USER_MSG_H

#include <stdint.h>

#define UI_MSG_BASE 0x00030000

typedef enum {
    UI_MSG_USER_EVENT = UI_MSG_BASE,
    UI_MSG_HOME,
    UI_MSG_REFRESH,
    UI_MSG_RELOAD_THEME,
    UI_MSG_CAMERA_START,
    UI_MSG_CAMERA_STOP,
    UI_MSG_CAMERA_PROCESS,
} UiMessageId_t;

uint32_t PubValueMsg(uint32_t messageId, uint32_t value);

#endif
