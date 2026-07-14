#include "user_msg.h"

#include "user_assert.h"

osMessageQueueId_t g_usbQueue;

void UserMsgInit(void)
{
    g_usbQueue = osMessageQueueNew(10U, sizeof(Message_t), NULL);
    ASSERT(g_usbQueue != NULL);
    ASSERT(SubMessageID(USB_MSG_ISR_HANDLER, g_usbQueue) == MSG_SUCCESS);
    ASSERT(SubMessageID(USB_MSG_SEND_CDC, g_usbQueue) == MSG_SUCCESS);
}
