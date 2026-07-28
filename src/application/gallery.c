#include "gallery.h"

#include <stdio.h>
#include <string.h>

#include "ff.h"
#include "user_memory.h"

#define GALLERY_DIRECTORY_PATH       "0:/camera"
#define GALLERY_PHOTO_NAME_PREFIX    "photo_"
#define GALLERY_PHOTO_NAME_SUFFIX    ".bmp"
#define GALLERY_PHOTO_NUMBER_DIGITS  6
#define GALLERY_BMP_FILE_HEADER_SIZE 14
#define GALLERY_BMP_INFO_HEADER_SIZE 40
#define GALLERY_BMP_MASK_SIZE        12
#define GALLERY_BMP_HEADER_SIZE      (GALLERY_BMP_FILE_HEADER_SIZE + GALLERY_BMP_INFO_HEADER_SIZE + GALLERY_BMP_MASK_SIZE)
#define GALLERY_BMP_COMPRESSION_BITFIELDS 3

static bool GalleryEnsureDirectory(void);
static bool GalleryParsePhotoNumber(const char *fileName, uint32_t *photoNumber);
static void GalleryBuildPhoto(GalleryPhoto_t *photo, uint32_t photoNumber, uint32_t fileSize);
static void GalleryInsertPhoto(GalleryPhoto_t *photos, uint32_t *photoCount, uint32_t capacity, const GalleryPhoto_t *photo);
static bool GalleryWriteExact(FIL *file, const void *data, uint32_t size);
static void GalleryPutLe16(uint8_t *data, uint16_t value);
static void GalleryPutLe32(uint8_t *data, uint32_t value);
static bool GalleryWriteBmp(FIL *file, const uint16_t *pixels, uint16_t width, uint16_t height, bool swapBytes);

bool GalleryInit(void)
{
    return GalleryEnsureDirectory();
}

bool GalleryGetPhotoCount(uint32_t *photoCount)
{
    DIR directory;
    FILINFO fileInfo;
    FRESULT result;
    uint32_t count = 0;
    uint32_t photoNumber;
    bool directoryReady;
    bool photoNameValid;

    if (photoCount == NULL) {
        return false;
    }
    *photoCount = 0;

    directoryReady = GalleryEnsureDirectory();
    if (!directoryReady) {
        return false;
    }
    result = f_opendir(&directory, GALLERY_DIRECTORY_PATH);
    if (result != FR_OK) {
        return false;
    }

    while (true) {
        result = f_readdir(&directory, &fileInfo);
        if ((result != FR_OK) || (fileInfo.fname[0] == '\0')) {
            break;
        }
        if ((fileInfo.fattrib & AM_DIR) != 0) {
            continue;
        }
        photoNameValid = GalleryParsePhotoNumber(fileInfo.fname, &photoNumber);
        if (photoNameValid) {
            count++;
        }
    }
    f_closedir(&directory);
    if (result != FR_OK) {
        return false;
    }

    *photoCount = count;
    return true;
}

bool GalleryGetPhotoList(GalleryPhoto_t *photos, uint32_t capacity, uint32_t *photoCount)
{
    DIR directory;
    FILINFO fileInfo;
    FRESULT result;
    GalleryPhoto_t photo;
    uint32_t count = 0;
    uint32_t photoNumber;
    bool directoryReady;
    bool photoNameValid;

    if ((photoCount == NULL) || ((photos == NULL) && (capacity != 0))) {
        return false;
    }
    *photoCount = 0;

    directoryReady = GalleryEnsureDirectory();
    if (!directoryReady) {
        return false;
    }
    result = f_opendir(&directory, GALLERY_DIRECTORY_PATH);
    if (result != FR_OK) {
        return false;
    }

    while (true) {
        result = f_readdir(&directory, &fileInfo);
        if ((result != FR_OK) || (fileInfo.fname[0] == '\0')) {
            break;
        }
        if ((fileInfo.fattrib & AM_DIR) != 0) {
            continue;
        }
        photoNameValid = GalleryParsePhotoNumber(fileInfo.fname, &photoNumber);
        if (!photoNameValid) {
            continue;
        }
        GalleryBuildPhoto(&photo, photoNumber, (uint32_t)fileInfo.fsize);
        GalleryInsertPhoto(photos, &count, capacity, &photo);
    }
    f_closedir(&directory);
    if (result != FR_OK) {
        return false;
    }

    *photoCount = count;
    return true;
}

bool GalleryGetNextPhotoNumber(uint32_t *photoNumber)
{
    DIR directory;
    FILINFO fileInfo;
    FRESULT result;
    uint32_t currentNumber;
    uint32_t maximumNumber = 0;
    bool directoryReady;
    bool photoNameValid;

    if (photoNumber == NULL) {
        return false;
    }

    directoryReady = GalleryEnsureDirectory();
    if (!directoryReady) {
        return false;
    }
    result = f_opendir(&directory, GALLERY_DIRECTORY_PATH);
    if (result != FR_OK) {
        return false;
    }

    while (true) {
        result = f_readdir(&directory, &fileInfo);
        if ((result != FR_OK) || (fileInfo.fname[0] == '\0')) {
            break;
        }
        if ((fileInfo.fattrib & AM_DIR) != 0) {
            continue;
        }
        photoNameValid = GalleryParsePhotoNumber(fileInfo.fname, &currentNumber);
        if (photoNameValid && (currentNumber > maximumNumber)) {
            maximumNumber = currentNumber;
        }
    }
    f_closedir(&directory);
    if ((result != FR_OK) || (maximumNumber >= GALLERY_MAX_PHOTO_NUMBER)) {
        return false;
    }

    *photoNumber = maximumNumber + 1;
    return true;
}

bool GallerySaveRgb565(const uint16_t *pixels, uint16_t width, uint16_t height, bool swapBytes, GalleryPhoto_t *photo)
{
    FIL file;
    FRESULT result;
    GalleryPhoto_t savedPhoto;
    uint32_t photoNumber;
    uint32_t rowStride;
    uint32_t fileSize;
    bool numberReady;
    bool writeResult;

    if ((pixels == NULL) || (width == 0) || (height == 0)) {
        return false;
    }

    numberReady = GalleryGetNextPhotoNumber(&photoNumber);
    if (!numberReady) {
        return false;
    }
    rowStride = (((uint32_t)width * sizeof(uint16_t)) + 3) & ~((uint32_t)3);
    fileSize = GALLERY_BMP_HEADER_SIZE + rowStride * height;
    GalleryBuildPhoto(&savedPhoto, photoNumber, fileSize);

    result = f_open(&file, savedPhoto.path, FA_CREATE_NEW | FA_WRITE);
    if (result != FR_OK) {
        return false;
    }
    writeResult = GalleryWriteBmp(&file, pixels, width, height, swapBytes);
    result = f_close(&file);
    if (!writeResult || (result != FR_OK)) {
        f_unlink(savedPhoto.path);
        return false;
    }

    if (photo != NULL) {
        *photo = savedPhoto;
    }
    return true;
}

static bool GalleryEnsureDirectory(void)
{
    FILINFO fileInfo;
    FRESULT result;

    result = f_stat(GALLERY_DIRECTORY_PATH, &fileInfo);
    if (result == FR_OK) {
        return (fileInfo.fattrib & AM_DIR) != 0;
    }
    if ((result != FR_NO_FILE) && (result != FR_NO_PATH)) {
        return false;
    }

    result = f_mkdir(GALLERY_DIRECTORY_PATH);
    return result == FR_OK;
}

static bool GalleryParsePhotoNumber(const char *fileName, uint32_t *photoNumber)
{
    const size_t prefixLength = sizeof(GALLERY_PHOTO_NAME_PREFIX) - 1;
    const size_t suffixLength = sizeof(GALLERY_PHOTO_NAME_SUFFIX) - 1;
    const size_t expectedLength = prefixLength + GALLERY_PHOTO_NUMBER_DIGITS + suffixLength;
    size_t fileNameLength;
    uint32_t number = 0;
    int compareResult;

    if ((fileName == NULL) || (photoNumber == NULL)) {
        return false;
    }
    fileNameLength = strlen(fileName);
    if (fileNameLength != expectedLength) {
        return false;
    }
    compareResult = memcmp(fileName, GALLERY_PHOTO_NAME_PREFIX, prefixLength);
    if (compareResult != 0) {
        return false;
    }
    compareResult = memcmp(fileName + prefixLength + GALLERY_PHOTO_NUMBER_DIGITS, GALLERY_PHOTO_NAME_SUFFIX, suffixLength);
    if (compareResult != 0) {
        return false;
    }

    for (uint32_t index = 0; index < GALLERY_PHOTO_NUMBER_DIGITS; index++) {
        char character = fileName[prefixLength + index];

        if ((character < '0') || (character > '9')) {
            return false;
        }
        number = number * 10 + (uint32_t)(character - '0');
    }
    if (number == 0) {
        return false;
    }

    *photoNumber = number;
    return true;
}

static void GalleryBuildPhoto(GalleryPhoto_t *photo, uint32_t photoNumber, uint32_t fileSize)
{
    photo->number = photoNumber;
    photo->fileSize = fileSize;
    snprintf(photo->path, sizeof(photo->path), GALLERY_DIRECTORY_PATH "/" GALLERY_PHOTO_NAME_PREFIX "%06lu" GALLERY_PHOTO_NAME_SUFFIX, (unsigned long)photoNumber);
}

static void GalleryInsertPhoto(GalleryPhoto_t *photos, uint32_t *photoCount, uint32_t capacity, const GalleryPhoto_t *photo)
{
    uint32_t insertIndex;
    uint32_t moveIndex;
    uint32_t oldCount;

    if (capacity == 0) {
        return;
    }

    oldCount = *photoCount;
    if ((oldCount == capacity) && (photo->number <= photos[oldCount - 1].number)) {
        return;
    }
    insertIndex = 0;
    while (insertIndex < oldCount) {
        if (photos[insertIndex].number < photo->number) {
            break;
        }
        insertIndex++;
    }
    if (oldCount < capacity) {
        moveIndex = oldCount;
        (*photoCount)++;
    } else {
        moveIndex = capacity - 1;
    }
    while (moveIndex > insertIndex) {
        photos[moveIndex] = photos[moveIndex - 1];
        moveIndex--;
    }
    photos[insertIndex] = *photo;
}

static bool GalleryWriteExact(FIL *file, const void *data, uint32_t size)
{
    FRESULT result;
    UINT writtenBytes = 0;

    result = f_write(file, data, size, &writtenBytes);
    return (result == FR_OK) && (writtenBytes == size);
}

static void GalleryPutLe16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
}

static void GalleryPutLe32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
    data[2] = (uint8_t)(value >> 16);
    data[3] = (uint8_t)(value >> 24);
}

static bool GalleryWriteBmp(FIL *file, const uint16_t *pixels, uint16_t width, uint16_t height, bool swapBytes)
{
    uint8_t header[GALLERY_BMP_HEADER_SIZE] = {0};
    uint8_t *rowBuffer;
    uint32_t rowStride;
    uint32_t imageSize;
    uint32_t fileSize;
    bool writeResult;

    rowStride = (((uint32_t)width * sizeof(uint16_t)) + 3) & ~((uint32_t)3);
    imageSize = rowStride * height;
    fileSize = GALLERY_BMP_HEADER_SIZE + imageSize;

    header[0] = 'B';
    header[1] = 'M';
    GalleryPutLe32(header + 2, fileSize);
    GalleryPutLe32(header + 10, GALLERY_BMP_HEADER_SIZE);
    GalleryPutLe32(header + 14, GALLERY_BMP_INFO_HEADER_SIZE);
    GalleryPutLe32(header + 18, width);
    GalleryPutLe32(header + 22, (uint32_t)(-(int32_t)height));
    GalleryPutLe16(header + 26, 1);
    GalleryPutLe16(header + 28, 16);
    GalleryPutLe32(header + 30, GALLERY_BMP_COMPRESSION_BITFIELDS);
    GalleryPutLe32(header + 34, imageSize);
    GalleryPutLe32(header + 38, 2835);
    GalleryPutLe32(header + 42, 2835);
    GalleryPutLe32(header + 54, 0xf800);
    GalleryPutLe32(header + 58, 0x07e0);
    GalleryPutLe32(header + 62, 0x001f);

    writeResult = GalleryWriteExact(file, header, sizeof(header));
    if (!writeResult) {
        return false;
    }

    rowBuffer = SRAM_MALLOC(rowStride);
    for (uint32_t y = 0; y < height; y++) {
        memset(rowBuffer, 0, rowStride);
        for (uint32_t x = 0; x < width; x++) {
            uint16_t pixel = pixels[y * width + x];

            if (swapBytes) {
                pixel = (uint16_t)((pixel << 8) | (pixel >> 8));
            }
            GalleryPutLe16(rowBuffer + x * sizeof(uint16_t), pixel);
        }
        writeResult = GalleryWriteExact(file, rowBuffer, rowStride);
        if (!writeResult) {
            break;
        }
    }
    SRAM_FREE(rowBuffer);
    return writeResult;
}
