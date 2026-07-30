#include "user_msg.h"

#include "user_assert.h"

osMessageQueueId_t g_usbQueue;
osMessageQueueId_t g_uiQueue;
osMessageQueueId_t g_backgroundQueue;
osMessageQueueId_t g_wirelessQueue;

void UserMsgInit(void)
{
    g_usbQueue = osMessageQueueNew(10U, sizeof(Message_t), NULL);
    ASSERT(g_usbQueue != NULL);
    ASSERT(SubMessageID(USB_MSG_ISR_HANDLER, g_usbQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(USB_MSG_SEND_CDC, g_usbQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(USB_MSG_STORAGE_LOCAL, g_usbQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(USB_MSG_STORAGE_MSC, g_usbQueue) == MSG_SUCCESS);

    g_uiQueue = osMessageQueueNew(10, sizeof(Message_t), NULL);
    ASSERT(g_uiQueue != NULL);
    ASSERT(SubMessageID(UI_MSG_USER_EVENT, g_uiQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(UI_MSG_HOME, g_uiQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(UI_MSG_REFRESH, g_uiQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(UI_MSG_RELOAD_THEME, g_uiQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(UI_MSG_CAMERA_START, g_uiQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(UI_MSG_CAMERA_STOP, g_uiQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(UI_MSG_CAMERA_PROCESS, g_uiQueue) == MSG_SUCCESS);

    g_backgroundQueue = osMessageQueueNew(10, sizeof(Message_t), NULL);
    ASSERT(g_backgroundQueue != NULL);
    ASSERT(SubMessageID(BACKGROUND_MSG_SECOND, g_backgroundQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(BACKGROUND_MSG_REFRESH_BATTERY, g_backgroundQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(BACKGROUND_MSG_LORA_IRQ, g_backgroundQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(BACKGROUND_MSG_EXECUTE, g_backgroundQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(BACKGROUND_MSG_AT_COMMAND, g_backgroundQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(BACKGROUND_MSG_LOCK_SCREEN, g_backgroundQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(BACKGROUND_MSG_UNLOCK_SCREEN, g_backgroundQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(BACKGROUND_MSG_QR_SCAN, g_backgroundQueue) == MSG_SUCCESS);

    g_wirelessQueue = osMessageQueueNew(10, sizeof(Message_t), NULL);
    ASSERT(g_wirelessQueue != NULL);
    ASSERT(SubMessageID(WIRELESS_MSG_LORA_SEND, g_wirelessQueue) == MSG_SUCCESS);
}
