#ifndef GENERAL_MSG_H
#define GENERAL_MSG_H

#include <stdint.h>

#define MSG_SUCCESS                     0U
#define MSG_MESSAGE_ID_ERROR            1U
#define MSG_SEND_ERROR                  2U
#define MSG_MEM_ERROR                   3U
#define MSG_NULL_QUEUE                  4U
#define MSG_QUEUE_ALREADY_REG_IN_MID    5U

typedef struct {
    uint32_t id;
    uint32_t value;
    uint8_t *buffer;
    uint32_t length;
} Message_t;

uint32_t PubBufferMsg(uint32_t messageId, const void *buffer, uint32_t length);
uint32_t PubValueBufferMsg(uint32_t messageId, uint32_t value,
                           const void *buffer, uint32_t length);
uint32_t PubValueMsg(uint32_t messageId, uint32_t value);
uint32_t GetWaitingMsgCount(uint32_t messageId);
uint32_t SubMessageID(uint32_t messageId, void *queue);

#endif
