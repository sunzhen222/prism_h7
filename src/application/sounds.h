#ifndef SOUNDS_H
#define SOUNDS_H

#include <stdbool.h>
#include <stdint.h>

#include "drv_flash.h"
#include "flash_map.h"

#define SOUNDS_BINARY_MAGIC      0x444e5350
#define SOUNDS_BINARY_VERSION    1
#define SOUNDS_BINARY_TOTAL_SIZE 18390
#define SOUND_RESOURCE_COUNT     1

#define SOUND_OFFSET_SHUTTER_HARD                     0x00000014
#define SOUND_SIZE_SHUTTER_HARD                       18370
#define SOUND_ADDRESS_SHUTTER_HARD                    (FLASH_BASE_ADDRESS + FLASH_ADDR_SOUNDS + SOUND_OFFSET_SHUTTER_HARD)

void SoundsInit(void);
bool SoundsIsReady(void);

#endif
