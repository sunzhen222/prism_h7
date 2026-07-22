#include "bmp_image.h"

#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifndef SIMULATOR
#include "ff.h"
#endif

#include "user_memory.h"

#define BMP_FILE_HEADER_SIZE       14
#define BMP_INFO_HEADER_SIZE       40
#define BMP_MAX_DIB_HEADER_SIZE    124
#define BMP_COMPRESSION_RGB        0
#define BMP_COMPRESSION_BITFIELDS  3
#define BMP_COMPRESSION_ALPHA_BITS 6

typedef struct {
#ifdef SIMULATOR
    FILE *handle;
#else
    FIL handle;
#endif
} BmpFile_t;

typedef struct {
    uint32_t pixelOffset;
    uint32_t dibSize;
    uint32_t width;
    uint32_t height;
    uint32_t rowStride;
    uint32_t compression;
    uint32_t redMask;
    uint32_t greenMask;
    uint32_t blueMask;
    uint32_t alphaMask;
    uint32_t paletteEntries;
    uint16_t bitsPerPixel;
    bool topDown;
} BmpInfo_t;

static bool BmpFileOpen(BmpFile_t *file, const char *path);
static bool BmpFileRead(BmpFile_t *file, void *data, uint32_t size);
static bool BmpFileSeek(BmpFile_t *file, uint32_t offset);
static void BmpFileClose(BmpFile_t *file);
static uint16_t ReadLe16(const uint8_t *data);
static uint32_t ReadLe32(const uint8_t *data);
static int32_t ReadLeS32(const uint8_t *data);
static bool BmpReadInfo(BmpFile_t *file, BmpInfo_t *info);
static bool BmpReadMasks(BmpFile_t *file, const uint8_t *dibHeader,
                         BmpInfo_t *info);
static bool BmpReadPalette(BmpFile_t *file, const BmpInfo_t *info,
                           uint32_t *palette);
static uint8_t BmpMaskTo8(uint32_t pixel, uint32_t mask);
static uint16_t BmpPixelToRgb565(const uint8_t *row, uint32_t bitOffset,
                                 uint32_t x, const BmpInfo_t *info,
                                 const uint32_t *palette);
static void BmpFillCircleAlpha(uint8_t *alpha, uint16_t width,
                               uint16_t height);

bool BmpLoadCenteredRgb565A8(const char *path, uint16_t outputWidth,
                             uint16_t outputHeight, uint8_t *outputData)
{
    BmpFile_t file;
    BmpInfo_t info;
    uint8_t *rowBuffer;
    uint8_t *outputAlpha;
    uint16_t *outputPixels;
    uint32_t *palette;
    uint32_t pixelCount;
    uint64_t rowPosition;
    uint64_t rowStrideBits;
    uint64_t firstBit;
    uint32_t firstByte;
    uint32_t bitOffset;
    uint32_t readBytes;
    uint32_t cropX;
    uint32_t cropY;
    bool opened;
    bool infoValid;
    bool paletteValid;
    bool seekResult;
    bool readResult;
    bool success;

    if ((path == NULL) || (outputData == NULL) ||
            (outputWidth == 0) || (outputHeight == 0)) {
        return false;
    }
    pixelCount = (uint32_t)outputWidth * outputHeight;
    outputPixels = (uint16_t *)outputData;
    outputAlpha = outputData + pixelCount * sizeof(uint16_t);
    memset(outputPixels, 0, (size_t)pixelCount * sizeof(uint16_t));
    BmpFillCircleAlpha(outputAlpha, outputWidth, outputHeight);

    opened = BmpFileOpen(&file, path);
    if (!opened) {
        return false;
    }

    rowBuffer = NULL;
    palette = NULL;
    success = false;
    infoValid = BmpReadInfo(&file, &info);
    if (!infoValid) {
        goto cleanup;
    }
    if ((info.width < outputWidth) || (info.height < outputHeight)) {
        goto cleanup;
    }

    cropX = (info.width - outputWidth) / 2;
    cropY = (info.height - outputHeight) / 2;
    firstBit = (uint64_t)cropX * info.bitsPerPixel;
    firstByte = (uint32_t)(firstBit / 8);
    bitOffset = (uint32_t)(firstBit % 8);
    rowStrideBits = (uint64_t)bitOffset +
                    ((uint64_t)outputWidth * info.bitsPerPixel);
    readBytes = (uint32_t)((rowStrideBits + 7) / 8);

    rowBuffer = SRAM_MALLOC(readBytes);
    if (info.paletteEntries != 0) {
        palette = SRAM_MALLOC(info.paletteEntries * sizeof(uint32_t));
        paletteValid = BmpReadPalette(&file, &info, palette);
        if (!paletteValid) {
            goto cleanup;
        }
    }

    for (uint32_t y = 0; y < outputHeight; y++) {
        uint32_t sourceY = cropY + y;
        uint32_t storageY;

        if (info.topDown) {
            storageY = sourceY;
        } else {
            storageY = info.height - 1 - sourceY;
        }
        rowPosition = (uint64_t)info.pixelOffset +
                      ((uint64_t)storageY * info.rowStride) + firstByte;
        if (rowPosition > UINT32_MAX) {
            goto cleanup;
        }

        seekResult = BmpFileSeek(&file, (uint32_t)rowPosition);
        if (!seekResult) {
            goto cleanup;
        }
        readResult = BmpFileRead(&file, rowBuffer, readBytes);
        if (!readResult) {
            goto cleanup;
        }

        for (uint32_t x = 0; x < outputWidth; x++) {
            outputPixels[(uint32_t)y * outputWidth + x] =
                BmpPixelToRgb565(rowBuffer, bitOffset, x, &info,
                                 palette);
        }
    }
    success = true;

cleanup:
    if (!success) {
        memset(outputPixels, 0, (size_t)pixelCount * sizeof(uint16_t));
    }
    if (palette != NULL) {
        SRAM_FREE(palette);
    }
    if (rowBuffer != NULL) {
        SRAM_FREE(rowBuffer);
    }
    BmpFileClose(&file);
    return success;
}

static void BmpFillCircleAlpha(uint8_t *alpha, uint16_t width,
                               uint16_t height)
{
    int32_t diameter;
    int32_t centerX;
    int32_t centerY;
    int32_t radiusSquared;

    diameter = width < height ? width : height;
    centerX = width;
    centerY = height;
    radiusSquared = diameter * diameter;

    for (uint32_t y = 0; y < height; y++) {
        int32_t deltaY;

        deltaY = (int32_t)(y * 2 + 1) - centerY;
        for (uint32_t x = 0; x < width; x++) {
            int32_t deltaX;
            int32_t distanceSquared;

            deltaX = (int32_t)(x * 2 + 1) - centerX;
            distanceSquared = deltaX * deltaX + deltaY * deltaY;
            alpha[y * width + x] = distanceSquared <= radiusSquared ?
                                   0xff : 0;
        }
    }
}

static bool BmpFileOpen(BmpFile_t *file, const char *path)
{
#ifdef SIMULATOR
    file->handle = fopen(path, "rb");
    return file->handle != NULL;
#else
    FRESULT result;

    result = f_open(&file->handle, path, FA_READ);
    return result == FR_OK;
#endif
}

static bool BmpFileRead(BmpFile_t *file, void *data, uint32_t size)
{
#ifdef SIMULATOR
    size_t readSize;

    readSize = fread(data, 1, size, file->handle);
    return readSize == size;
#else
    FRESULT result;
    UINT readSize;

    result = f_read(&file->handle, data, size, &readSize);
    return (result == FR_OK) && (readSize == size);
#endif
}

static bool BmpFileSeek(BmpFile_t *file, uint32_t offset)
{
#ifdef SIMULATOR
    int result;

    result = fseek(file->handle, (long)offset, SEEK_SET);
    return result == 0;
#else
    FRESULT result;

    result = f_lseek(&file->handle, offset);
    return result == FR_OK;
#endif
}

static void BmpFileClose(BmpFile_t *file)
{
#ifdef SIMULATOR
    fclose(file->handle);
#else
    f_close(&file->handle);
#endif
}

static uint16_t ReadLe16(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint32_t ReadLe32(const uint8_t *data)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) |
           ((uint32_t)data[3] << 24);
}

static int32_t ReadLeS32(const uint8_t *data)
{
    return (int32_t)ReadLe32(data);
}

static bool BmpReadInfo(BmpFile_t *file, BmpInfo_t *info)
{
    uint8_t fileHeader[BMP_FILE_HEADER_SIZE];
    uint8_t dibHeader[BMP_MAX_DIB_HEADER_SIZE] = {0};
    uint64_t rowBits;
    int32_t width;
    int32_t height;
    uint32_t remainingSize;
    uint32_t readSize;
    uint32_t maxPaletteEntries;
    uint16_t planes;
    bool readResult;
    bool masksValid;

    readResult = BmpFileRead(file, fileHeader, sizeof(fileHeader));
    if (!readResult) {
        return false;
    }
    if ((fileHeader[0] != 'B') || (fileHeader[1] != 'M')) {
        return false;
    }
    info->pixelOffset = ReadLe32(fileHeader + 10);

    readResult = BmpFileRead(file, dibHeader, sizeof(uint32_t));
    if (!readResult) {
        return false;
    }
    info->dibSize = ReadLe32(dibHeader);
    if (info->dibSize < BMP_INFO_HEADER_SIZE) {
        return false;
    }
    remainingSize = info->dibSize - sizeof(uint32_t);
    readSize = remainingSize;
    if (readSize > (sizeof(dibHeader) - sizeof(uint32_t))) {
        readSize = sizeof(dibHeader) - sizeof(uint32_t);
    }
    readResult = BmpFileRead(file, dibHeader + sizeof(uint32_t), readSize);
    if (!readResult) {
        return false;
    }

    width = ReadLeS32(dibHeader + 4);
    height = ReadLeS32(dibHeader + 8);
    if ((width <= 0) || (height == 0)) {
        return false;
    }
    planes = ReadLe16(dibHeader + 12);
    if (planes != 1) {
        return false;
    }
    info->bitsPerPixel = ReadLe16(dibHeader + 14);
    if ((info->bitsPerPixel != 1) && (info->bitsPerPixel != 4) &&
            (info->bitsPerPixel != 8) && (info->bitsPerPixel != 16) &&
            (info->bitsPerPixel != 24) && (info->bitsPerPixel != 32)) {
        return false;
    }
    info->compression = ReadLe32(dibHeader + 16);
    if ((info->compression != BMP_COMPRESSION_RGB) &&
            (info->compression != BMP_COMPRESSION_BITFIELDS) &&
            (info->compression != BMP_COMPRESSION_ALPHA_BITS)) {
        return false;
    }
    if ((info->bitsPerPixel < 16) &&
            (info->compression != BMP_COMPRESSION_RGB)) {
        return false;
    }
    if ((info->bitsPerPixel == 24) &&
            (info->compression != BMP_COMPRESSION_RGB)) {
        return false;
    }

    info->width = (uint32_t)width;
    info->topDown = height < 0;
    if (info->topDown) {
        info->height = (uint32_t)(-(int64_t)height);
    } else {
        info->height = (uint32_t)height;
    }
    rowBits = (uint64_t)info->width * info->bitsPerPixel;
    rowBits = (rowBits + 31) & ~((uint64_t)31);
    if ((rowBits / 8) > UINT32_MAX) {
        return false;
    }
    info->rowStride = (uint32_t)(rowBits / 8);

    info->paletteEntries = 0;
    if (info->bitsPerPixel <= 8) {
        maxPaletteEntries = (uint32_t)1 << info->bitsPerPixel;
        info->paletteEntries = ReadLe32(dibHeader + 32);
        if (info->paletteEntries == 0) {
            info->paletteEntries = maxPaletteEntries;
        }
        if (info->paletteEntries > maxPaletteEntries) {
            return false;
        }
    }

    masksValid = BmpReadMasks(file, dibHeader, info);
    return masksValid;
}

static bool BmpReadMasks(BmpFile_t *file, const uint8_t *dibHeader,
                         BmpInfo_t *info)
{
    uint8_t masks[16];
    uint32_t maskBytes;
    bool seekResult;
    bool readResult;

    info->redMask = 0;
    info->greenMask = 0;
    info->blueMask = 0;
    info->alphaMask = 0;

    if (info->compression == BMP_COMPRESSION_RGB) {
        if (info->bitsPerPixel == 16) {
            info->redMask = 0x7c00;
            info->greenMask = 0x03e0;
            info->blueMask = 0x001f;
        } else if (info->bitsPerPixel == 32) {
            info->redMask = 0x00ff0000;
            info->greenMask = 0x0000ff00;
            info->blueMask = 0x000000ff;
        }
        return true;
    }

    if ((info->bitsPerPixel != 16) && (info->bitsPerPixel != 32)) {
        return false;
    }
    if (info->dibSize >= 52) {
        info->redMask = ReadLe32(dibHeader + 40);
        info->greenMask = ReadLe32(dibHeader + 44);
        info->blueMask = ReadLe32(dibHeader + 48);
        if (info->dibSize >= 56) {
            info->alphaMask = ReadLe32(dibHeader + 52);
        }
    } else {
        maskBytes = info->compression == BMP_COMPRESSION_ALPHA_BITS ? 16 : 12;
        seekResult = BmpFileSeek(file, BMP_FILE_HEADER_SIZE + info->dibSize);
        if (!seekResult) {
            return false;
        }
        readResult = BmpFileRead(file, masks, maskBytes);
        if (!readResult) {
            return false;
        }
        info->redMask = ReadLe32(masks);
        info->greenMask = ReadLe32(masks + 4);
        info->blueMask = ReadLe32(masks + 8);
        if (maskBytes == 16) {
            info->alphaMask = ReadLe32(masks + 12);
        }
    }

    return (info->redMask != 0) && (info->greenMask != 0) &&
           (info->blueMask != 0);
}

static bool BmpReadPalette(BmpFile_t *file, const BmpInfo_t *info,
                           uint32_t *palette)
{
    uint32_t paletteOffset;
    bool seekResult;

    paletteOffset = BMP_FILE_HEADER_SIZE + info->dibSize;
    seekResult = BmpFileSeek(file, paletteOffset);
    if (!seekResult) {
        return false;
    }
    return BmpFileRead(file, palette,
                       info->paletteEntries * sizeof(uint32_t));
}

static uint8_t BmpMaskTo8(uint32_t pixel, uint32_t mask)
{
    uint32_t shift;
    uint32_t maximum;
    uint32_t value;

    if (mask == 0) {
        return 255;
    }
    shift = 0;
    while (((mask >> shift) & 1) == 0) {
        shift++;
    }
    maximum = mask >> shift;
    value = (pixel & mask) >> shift;
    return (uint8_t)(((uint64_t)value * 255 + (maximum / 2)) / maximum);
}

static uint16_t BmpPixelToRgb565(const uint8_t *row, uint32_t bitOffset,
                                 uint32_t x, const BmpInfo_t *info,
                                 const uint32_t *palette)
{
    uint32_t pixel;
    uint32_t paletteIndex;
    uint32_t pixelBit;
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t alpha;

    red = 0;
    green = 0;
    blue = 0;
    alpha = 255;
    if (info->bitsPerPixel == 1) {
        pixelBit = bitOffset + x;
        paletteIndex = (row[pixelBit / 8] >> (7 - (pixelBit % 8))) & 1;
        if (paletteIndex < info->paletteEntries) {
            pixel = palette[paletteIndex];
            blue = (uint8_t)pixel;
            green = (uint8_t)(pixel >> 8);
            red = (uint8_t)(pixel >> 16);
        }
    } else if (info->bitsPerPixel == 4) {
        pixelBit = bitOffset + (x * 4);
        pixel = row[pixelBit / 8];
        if ((pixelBit % 8) == 0) {
            paletteIndex = pixel >> 4;
        } else {
            paletteIndex = pixel & 0x0f;
        }
        if (paletteIndex < info->paletteEntries) {
            pixel = palette[paletteIndex];
            blue = (uint8_t)pixel;
            green = (uint8_t)(pixel >> 8);
            red = (uint8_t)(pixel >> 16);
        }
    } else if (info->bitsPerPixel == 8) {
        paletteIndex = row[x];
        if (paletteIndex < info->paletteEntries) {
            pixel = palette[paletteIndex];
            blue = (uint8_t)pixel;
            green = (uint8_t)(pixel >> 8);
            red = (uint8_t)(pixel >> 16);
        }
    } else if (info->bitsPerPixel == 16) {
        pixel = ReadLe16(row + (x * 2));
        red = BmpMaskTo8(pixel, info->redMask);
        green = BmpMaskTo8(pixel, info->greenMask);
        blue = BmpMaskTo8(pixel, info->blueMask);
        if (info->alphaMask != 0) {
            alpha = BmpMaskTo8(pixel, info->alphaMask);
        }
    } else if (info->bitsPerPixel == 24) {
        blue = row[x * 3];
        green = row[x * 3 + 1];
        red = row[x * 3 + 2];
    } else {
        pixel = ReadLe32(row + (x * 4));
        red = BmpMaskTo8(pixel, info->redMask);
        green = BmpMaskTo8(pixel, info->greenMask);
        blue = BmpMaskTo8(pixel, info->blueMask);
        if (info->alphaMask != 0) {
            alpha = BmpMaskTo8(pixel, info->alphaMask);
        }
    }

    if (alpha != 255) {
        red = (uint8_t)(((uint32_t)red * alpha + 127) / 255);
        green = (uint8_t)(((uint32_t)green * alpha + 127) / 255);
        blue = (uint8_t)(((uint32_t)blue * alpha + 127) / 255);
    }
    return (uint16_t)(((uint16_t)(red & 0xf8) << 8) |
                      ((uint16_t)(green & 0xfc) << 3) |
                      (blue >> 3));
}
