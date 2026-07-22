#ifndef SIMULATOR_COMMAND_LORA_CHAT_H
#define SIMULATOR_COMMAND_LORA_CHAT_H

#include <stdint.h>

void SendLoraChat(const char *username, const char *text,
                  uint32_t avatarColor);

#endif
