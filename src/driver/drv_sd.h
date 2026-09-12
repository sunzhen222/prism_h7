#ifndef DRV_SD_H
#define DRV_SD_H

#include <stdbool.h>
#include <stdint.h>

#define SD_BLOCK_SIZE 512U

void SdInit(void);
int32_t SdCheckConnection(void);
bool SdIsInserted(void);
bool SdIsReady(void);
bool SdCardInitialize(void);
void SdCardDeinit(void);
bool SdReadBlocks(uint8_t *data, uint32_t block, uint32_t count);
bool SdWriteBlocks(const uint8_t *data, uint32_t block, uint32_t count);
bool SdSync(uint32_t timeoutMs);
uint32_t SdBlockCount(void);

#endif
