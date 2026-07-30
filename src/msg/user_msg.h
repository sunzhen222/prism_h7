#ifndef USER_MSG_H
#define USER_MSG_H

#include "cmsis_os2.h"
#include "general_msg.h"

#define USB_MSG_BASE        0x00020000
#define UI_MSG_BASE         0x00030000
#define BACKGROUND_MSG_BASE 0x00040000
#define WIRELESS_MSG_BASE   0x00050000

typedef enum {
    USB_MSG_ISR_HANDLER = USB_MSG_BASE,
    USB_MSG_SEND_CDC,
    USB_MSG_STORAGE_LOCAL,
    USB_MSG_STORAGE_MSC,
} UsbMessageId_t;

typedef enum {
    UI_MSG_USER_EVENT = UI_MSG_BASE,
    UI_MSG_HOME,
    UI_MSG_REFRESH,
    UI_MSG_RELOAD_THEME,
    UI_MSG_CAMERA_START,
    UI_MSG_CAMERA_STOP,
    UI_MSG_CAMERA_PROCESS,
} UiMessageId_t;

typedef enum {
    BACKGROUND_MSG_SECOND = BACKGROUND_MSG_BASE,
    BACKGROUND_MSG_REFRESH_BATTERY,
    BACKGROUND_MSG_LORA_IRQ,
    BACKGROUND_MSG_EXECUTE,
    BACKGROUND_MSG_AT_COMMAND,
    BACKGROUND_MSG_LOCK_SCREEN,
    BACKGROUND_MSG_UNLOCK_SCREEN,
    BACKGROUND_MSG_QR_SCAN,
} BackgroundMessageId_t;

typedef enum {
    WIRELESS_MSG_LORA_SEND = WIRELESS_MSG_BASE,
} WirelessMessageId_t;

extern osMessageQueueId_t g_usbQueue;
extern osMessageQueueId_t g_uiQueue;
extern osMessageQueueId_t g_backgroundQueue;
extern osMessageQueueId_t g_wirelessQueue;

void UserMsgInit(void);

#endif
