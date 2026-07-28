#include "gallery.h"

#include <stdio.h>
#include <string.h>

#include "ff.h"
#define TJE_IMPLEMENTATION
#include "tiny_jpeg.h"
#include "user_memory.h"

#define GALLERY_DIRECTORY_PATH       "0:/camera"
#define GALLERY_PHOTO_NAME_PREFIX    "photo_"
#define GALLERY_PHOTO_NAME_SUFFIX    ".jpg"
#define GALLERY_PHOTO_NUMBER_DIGITS  6
#define GALLERY_JPEG_QUALITY         2

typedef struct {
    FIL *file;
    bool writeResult;
} GalleryJpegWriter_t;

static bool GalleryEnsureDirectory(void);
static bool GalleryParsePhotoNumber(const char *fileName, uint32_t *photoNumber);
static void GalleryBuildPhoto(GalleryPhoto_t *photo, uint32_t photoNumber, uint32_t fileSize);
static void GalleryInsertPhoto(GalleryPhoto_t *photos, uint32_t *photoCount, uint32_t capacity, const GalleryPhoto_t *photo);
static bool GalleryWriteExact(FIL *file, const void *data, uint32_t size);
static void GalleryJpegWrite(void *context, void *data, int size);
static bool GalleryWriteJpeg(FIL *file, const uint16_t *pixels, uint16_t width, uint16_t height, bool swapBytes);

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
    bool numberReady;
    bool writeResult;

    if ((pixels == NULL) || (width == 0) || (height == 0)) {
        return false;
    }

    numberReady = GalleryGetNextPhotoNumber(&photoNumber);
    if (!numberReady) {
        return false;
    }
    GalleryBuildPhoto(&savedPhoto, photoNumber, 0);

    result = f_open(&file, savedPhoto.path, FA_CREATE_NEW | FA_WRITE);
    if (result != FR_OK) {
        return false;
    }
    writeResult = GalleryWriteJpeg(&file, pixels, width, height, swapBytes);
    if (writeResult) {
        savedPhoto.fileSize = (uint32_t)f_size(&file);
    }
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

static void GalleryJpegWrite(void *context, void *data, int size)
{
    GalleryJpegWriter_t *writer = context;
    bool writeResult;

    if (!writer->writeResult) {
        return;
    }
    writeResult = GalleryWriteExact(writer->file, data, (uint32_t)size);
    writer->writeResult = writeResult;
}

static bool GalleryWriteJpeg(FIL *file, const uint16_t *pixels, uint16_t width, uint16_t height, bool swapBytes)
{
    GalleryJpegWriter_t writer = {
        .file = file,
        .writeResult = true,
    };
    uint8_t *rgbBuffer;
    uint32_t pixelCount;
    int encodeResult;

    pixelCount = (uint32_t)width * height;
    rgbBuffer = EXT_MALLOC(pixelCount * 3);
    for (uint32_t index = 0; index < pixelCount; index++) {
        uint16_t pixel = pixels[index];

        if (swapBytes) {
            pixel = (uint16_t)((pixel << 8) | (pixel >> 8));
        }
        rgbBuffer[index * 3] = (uint8_t)(((pixel >> 11) * 255 + 15) / 31);
        rgbBuffer[index * 3 + 1] = (uint8_t)((((pixel >> 5) & 0x3f) * 255 + 31) / 63);
        rgbBuffer[index * 3 + 2] = (uint8_t)(((pixel & 0x1f) * 255 + 15) / 31);
    }
    encodeResult = tje_encode_with_func(GalleryJpegWrite, &writer, GALLERY_JPEG_QUALITY, width, height, 3, rgbBuffer);
    EXT_FREE(rgbBuffer);
    return (encodeResult != 0) && writer.writeResult;
}
