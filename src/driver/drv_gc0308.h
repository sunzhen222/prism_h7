#ifndef DRV_GC0308_H
#define DRV_GC0308_H

#include <stdbool.h>
#include <stdint.h>

#define GC0308_CHIP_ID 0x9BU

bool Gc0308Init(void);
bool Gc0308SetTestPattern(bool enable);
bool Gc0308ReadRegister(uint8_t address, uint8_t *value);
uint8_t Gc0308GetChipId(void);

#endif
