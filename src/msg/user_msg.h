#ifndef USER_MSG_H
#define USER_MSG_H

#include "cmsis_os2.h"
#include "general_msg.h"

#define USB_MSG_BASE 0x00020000U

typedef enum {
    USB_MSG_ISR_HANDLER = USB_MSG_BASE,
    USB_MSG_SEND_CDC,
} UsbMessageId_t;

extern osMessageQueueId_t g_usbQueue;

void UserMsgInit(void);

#endif
