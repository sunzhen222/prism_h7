#include "ui_image.h"

#ifndef SIMULATOR
#include "crc.h"
#include "drv_flash.h"
#include "flash_map.h"
#include "image_offsets.h"
#include "images_declare.h"

#define NOR_IMAGE_MAGIC 0x474D4950

typedef struct {
    uint32_t magic;
    uint32_t formatVersion;
    uint32_t totalSize;
    uint32_t imageCount;
    uint32_t payloadCrc;
} NorImageHeader_t;

_Static_assert(sizeof(NorImageHeader_t) == 20, "invalid nor image header size");
#endif

static bool g_imageReady;

void UiImageInit(void)
{
#ifdef SIMULATOR
    g_imageReady = true;
#else
    const NorImageHeader_t *header;
    const uint8_t *payload;
    uint32_t payloadSize;
    uint32_t payloadCrc;

    g_imageReady = false;
    header = (const NorImageHeader_t *)(FLASH_BASE_ADDRESS + FLASH_ADDR_IMAGES);
    if ((header->magic != NOR_IMAGE_MAGIC) ||
            (header->formatVersion != UI_IMAGE_BINARY_VERSION) ||
            (header->totalSize != UI_IMAGE_BINARY_TOTAL_SIZE) ||
            (header->imageCount != UI_EXTERNAL_IMAGE_COUNT) ||
            (header->totalSize < sizeof(NorImageHeader_t)) ||
            (header->totalSize > FLASH_SIZE_IMAGES)) {
        return;
    }

    payload = (const uint8_t *)header + sizeof(NorImageHeader_t);
    payloadSize = header->totalSize - sizeof(NorImageHeader_t);
    payloadCrc = crc32_ieee(0, payload, payloadSize);
    if (payloadCrc != header->payloadCrc) {
        return;
    }
    g_imageReady = true;
#endif
}

bool UiImageIsReady(void)
{
    return g_imageReady;
}
