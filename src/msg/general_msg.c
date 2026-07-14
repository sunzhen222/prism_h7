#include "general_msg.h"

#include <string.h>

#include "cmsis_os2.h"
#include "user_memory.h"

typedef struct QueueNode {
    osMessageQueueId_t queue;
    struct QueueNode *next;
} QueueNode_t;

typedef struct MessageNode {
    uint32_t messageId;
    QueueNode_t *queueList;
    struct MessageNode *next;
} MessageNode_t;

static MessageNode_t g_messageListHead;

static osMessageQueueId_t GetQueueFromMid(uint32_t messageId, uint32_t index);
static uint32_t PublishMessage(uint32_t messageId, uint32_t value,
                               const void *buffer, uint32_t length);

uint32_t PubBufferMsg(uint32_t messageId, const void *buffer, uint32_t length)
{
    return PublishMessage(messageId, 0U, buffer, length);
}

uint32_t PubValueBufferMsg(uint32_t messageId, uint32_t value,
                           const void *buffer, uint32_t length)
{
    return PublishMessage(messageId, value, buffer, length);
}

uint32_t PubValueMsg(uint32_t messageId, uint32_t value)
{
    return PublishMessage(messageId, value, NULL, 0U);
}

uint32_t GetWaitingMsgCount(uint32_t messageId)
{
    uint32_t count = 0U;

    for (uint32_t index = 0U;; index++) {
        osMessageQueueId_t queue = GetQueueFromMid(messageId, index);

        if (queue == NULL) {
            return count;
        }
        count += osMessageQueueGetCount(queue);
    }
}

uint32_t SubMessageID(uint32_t messageId, void *queueHandle)
{
    MessageNode_t *messageNode = &g_messageListHead;
    osMessageQueueId_t queue = (osMessageQueueId_t)queueHandle;

    if (queue == NULL) {
        return MSG_NULL_QUEUE;
    }
    if (messageId == 0U) {
        return MSG_MESSAGE_ID_ERROR;
    }

    while ((messageNode->messageId != 0U) &&
            (messageNode->messageId != messageId)) {
        if (messageNode->next == NULL) {
            messageNode->next = SRAM_MALLOC(sizeof(MessageNode_t));
            if (messageNode->next == NULL) {
                return MSG_MEM_ERROR;
            }
            memset(messageNode->next, 0, sizeof(MessageNode_t));
        }
        messageNode = messageNode->next;
    }

    if (messageNode->messageId == 0U) {
        messageNode->messageId = messageId;
    }

    QueueNode_t **queueNode = &messageNode->queueList;
    while (*queueNode != NULL) {
        if ((*queueNode)->queue == queue) {
            return MSG_QUEUE_ALREADY_REG_IN_MID;
        }
        queueNode = &(*queueNode)->next;
    }

    *queueNode = SRAM_MALLOC(sizeof(QueueNode_t));
    if (*queueNode == NULL) {
        return MSG_MEM_ERROR;
    }
    (*queueNode)->queue = queue;
    (*queueNode)->next = NULL;
    return MSG_SUCCESS;
}

static uint32_t PublishMessage(uint32_t messageId, uint32_t value,
                               const void *buffer, uint32_t length)
{
    Message_t message = {
        .id = messageId,
        .value = value,
        .buffer = NULL,
        .length = length,
    };

    if (((buffer == NULL) && (length != 0U)) ||
            ((buffer != NULL) && (length == 0U))) {
        return MSG_MEM_ERROR;
    }

    for (uint32_t index = 0U;; index++) {
        osMessageQueueId_t queue = GetQueueFromMid(messageId, index);

        if (queue == NULL) {
            return (index == 0U) ? MSG_MESSAGE_ID_ERROR : MSG_SUCCESS;
        }
        if (osMessageQueueGetSpace(queue) == 0U) {
            return MSG_SEND_ERROR;
        }

        if (length != 0U) {
            message.buffer = SRAM_MALLOC(length);
            if (message.buffer == NULL) {
                return MSG_MEM_ERROR;
            }
            memcpy(message.buffer, buffer, length);
        }

        if (osMessageQueuePut(queue, &message, 0U, 0U) != osOK) {
            if (message.buffer != NULL) {
                SRAM_FREE(message.buffer);
                message.buffer = NULL;
            }
            return MSG_SEND_ERROR;
        }
        message.buffer = NULL;
    }
}

static osMessageQueueId_t GetQueueFromMid(uint32_t messageId, uint32_t index)
{
    MessageNode_t *messageNode = &g_messageListHead;

    while ((messageNode != NULL) &&
            (messageNode->messageId != messageId)) {
        messageNode = messageNode->next;
    }
    if (messageNode == NULL) {
        return NULL;
    }

    QueueNode_t *queueNode = messageNode->queueList;
    while ((queueNode != NULL) && (index != 0U)) {
        queueNode = queueNode->next;
        index--;
    }
    return (queueNode == NULL) ? NULL : queueNode->queue;
}
