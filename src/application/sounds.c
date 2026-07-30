#include "sounds.h"

#include "crc.h"

typedef struct {
    uint32_t magic;
    uint32_t formatVersion;
    uint32_t totalSize;
    uint32_t soundCount;
    uint32_t payloadCrc;
} NorSoundHeader_t;

_Static_assert(sizeof(NorSoundHeader_t) == 20, "invalid nor sound header size");

static bool g_soundsReady;

void SoundsInit(void)
{
    const NorSoundHeader_t *header;
    const uint8_t *payload;
    uint32_t payloadSize;
    uint32_t payloadCrc;

    g_soundsReady = false;
    header = (const NorSoundHeader_t *)(FLASH_BASE_ADDRESS + FLASH_ADDR_SOUNDS);
    if ((header->magic != SOUNDS_BINARY_MAGIC) ||
            (header->formatVersion != SOUNDS_BINARY_VERSION) ||
            (header->totalSize != SOUNDS_BINARY_TOTAL_SIZE) ||
            (header->soundCount != SOUND_RESOURCE_COUNT) ||
            (header->totalSize < sizeof(NorSoundHeader_t)) ||
            (header->totalSize > FLASH_SIZE_SOUNDS)) {
        return;
    }

    payload = (const uint8_t *)header + sizeof(NorSoundHeader_t);
    payloadSize = header->totalSize - sizeof(NorSoundHeader_t);
    payloadCrc = crc32_ieee(0, payload, payloadSize);
    if (payloadCrc != header->payloadCrc) {
        return;
    }
    g_soundsReady = true;
}

bool SoundsIsReady(void)
{
    return g_soundsReady;
}
