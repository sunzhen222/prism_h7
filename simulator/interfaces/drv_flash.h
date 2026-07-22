#ifndef SIMULATOR_DRV_FLASH_H
#define SIMULATOR_DRV_FLASH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FLASH_SIZE_BYTES   (16 * 1024 * 1024)
#define FLASH_SECTOR_BYTES (4 * 1024)

void FlashInit(void);
bool FlashRead(uint32_t offset, void *data, size_t length);
bool FlashEraseSector(uint32_t offset);
bool FlashProgram(uint32_t offset, const void *data, size_t length);
uint32_t FlashJedecId(void);

#endif
