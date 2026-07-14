#ifndef DRV_FLASH_H
#define DRV_FLASH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FLASH_BASE_ADDRESS 0x90000000U
#define FLASH_SIZE_BYTES   (16U * 1024U * 1024U)
#define FLASH_MEMORY       ((const uint8_t *)FLASH_BASE_ADDRESS)

void FlashInit(void);
bool FlashRead(uint32_t offset, void *data, size_t length);
uint32_t FlashJedecId(void);

#endif
