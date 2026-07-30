#include "gallery.h"

#include <stdio.h>
#include <string.h>

#include "ff.h"
#define TJE_IMPLEMENTATION
#include "tiny_jpeg.h"
#include "tjpgd.h"
#include "user_fs.h"
#include "user_memory.h"

#define GALLERY_DIRECTORY_PATH       "0:/camera"
#define GALLERY_PHOTO_NAME_PREFIX    "photo_"
#define GALLERY_PHOTO_NAME_SUFFIX    ".jpg"
#define GALLERY_PHOTO_NUMBER_DIGITS  6
#define GALLERY_JPEG_QUALITY         2
#define GALLERY_JPEG_WORK_BUFFER_SIZE 4096
#define GALLERY_THUMBNAIL_PIXELS      (GALLERY_THUMBNAIL_WIDTH * GALLERY_THUMBNAIL_HEIGHT)
#define GALLERY_THUMBNAIL_BYTES       (GALLERY_THUMBNAIL_PIXELS * sizeof(uint16_t))

typedef struct {
    FIL *file;
    bool writeResult;
} GalleryJpegWriter_t;

typedef struct {
    FIL *file;
    uint16_t *pixels;
    uint16_t sourceWidth;
    uint16_t sourceHeight;
} GalleryJpegReader_t;

static char *g_galleryPhotoPaths;
static uint16_t *g_galleryThumbnailPixels;
static uint32_t g_galleryPhotoCount;
static bool g_galleryThumbnailCacheReady;

static bool GalleryEnsureDirectory(void);
static bool GalleryBuildThumbnailCache(void);
static void GalleryClearThumbnailCache(void);
static bool GalleryAddCachedPhoto(const GalleryPhoto_t *photo, const uint16_t *pixels, uint16_t width, uint16_t height, bool swapBytes);
static bool GalleryDecodeThumbnail(const char *path, uint16_t *pixels);
static size_t GalleryJpegInput(JDEC *decoder, uint8_t *buffer, size_t size);
static int GalleryJpegOutput(JDEC *decoder, void *bitmap, JRECT *rectangle);
static void GalleryScaleRgb565(const uint16_t *source, uint16_t sourceWidth, uint16_t sourceHeight, bool swapBytes, uint16_t *destination);
static bool GalleryParsePhotoNumber(const char *fileName, uint32_t *photoNumber);
static void GalleryBuildPhoto(GalleryPhoto_t *photo, uint32_t photoNumber, uint32_t fileSize);
static void GalleryInsertPhoto(GalleryPhoto_t *photos, uint32_t *photoCount, uint32_t capacity, const GalleryPhoto_t *photo);
static void GalleryInsertPhotoPath(char *paths, uint32_t *photoCount, uint32_t capacity, uint32_t pathStride, const char *path);
static bool GalleryWriteExact(FIL *file, const void *data, uint32_t size);
static void GalleryJpegWrite(void *context, void *data, int size);
static bool GalleryWriteJpeg(FIL *file, const uint16_t *pixels, uint16_t width, uint16_t height, bool swapBytes);

bool GalleryInit(void)
{
    bool directoryReady;
    bool cacheReady;

    if (g_galleryThumbnailCacheReady) {
        return true;
    }
    directoryReady = GalleryEnsureDirectory();
    if (!directoryReady) {
        return false;
    }
    cacheReady = GalleryBuildThumbnailCache();
    return cacheReady;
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

bool GalleryGetPhotoPathList(char *paths, uint32_t capacity, uint32_t pathStride, uint32_t *photoCount)
{
    DIR directory;
    FILINFO fileInfo;
    FRESULT result;
    GalleryPhoto_t photo;
    uint32_t count = 0;
    uint32_t photoNumber;
    bool directoryReady;
    bool photoNameValid;

    if ((photoCount == NULL) || ((paths == NULL) && (capacity != 0)) || (pathStride < GALLERY_PHOTO_PATH_SIZE)) {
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
        GalleryInsertPhotoPath(paths, &count, capacity, pathStride, photo.path);
    }
    f_closedir(&directory);
    if (result != FR_OK) {
        return false;
    }

    *photoCount = count;
    return true;
}

bool GalleryThumbnailCacheReady(void)
{
    return g_galleryThumbnailCacheReady;
}

uint32_t GalleryGetCachedPhotoCount(void)
{
    return g_galleryPhotoCount;
}

const char *GalleryGetCachedPhotoPath(uint32_t photoIndex)
{
    if (photoIndex >= g_galleryPhotoCount) {
        return NULL;
    }
    return g_galleryPhotoPaths + (size_t)photoIndex * GALLERY_PHOTO_PATH_SIZE;
}

const uint16_t *GalleryGetCachedThumbnail(uint32_t photoIndex)
{
    if (photoIndex >= g_galleryPhotoCount) {
        return NULL;
    }
    return g_galleryThumbnailPixels + (size_t)photoIndex * GALLERY_THUMBNAIL_PIXELS;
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
    bool cacheUpdated;
    bool accessReady;

    if ((pixels == NULL) || (width == 0) || (height == 0)) {
        return false;
    }

    accessReady = FsMcuAccessBegin();
    if (!accessReady) {
        return false;
    }

    numberReady = GalleryGetNextPhotoNumber(&photoNumber);
    if (!numberReady) {
        FsMcuAccessEnd();
        return false;
    }
    GalleryBuildPhoto(&savedPhoto, photoNumber, 0);

    result = f_open(&file, savedPhoto.path, FA_CREATE_NEW | FA_WRITE);
    if (result != FR_OK) {
        FsMcuAccessEnd();
        return false;
    }
    writeResult = GalleryWriteJpeg(&file, pixels, width, height, swapBytes);
    if (writeResult) {
        savedPhoto.fileSize = (uint32_t)f_size(&file);
    }
    result = f_close(&file);
    if (!writeResult || (result != FR_OK)) {
        f_unlink(savedPhoto.path);
        FsMcuAccessEnd();
        return false;
    }

    if (photo != NULL) {
        *photo = savedPhoto;
    }
    cacheUpdated = GalleryAddCachedPhoto(&savedPhoto, pixels, width, height, swapBytes);
    if (!cacheUpdated) {
        printf("gallery: thumbnail cache update failed\n");
    }
    FsMcuAccessEnd();
    return true;
}

bool GalleryDeletePhotos(const uint8_t *selectedPhotos, uint32_t photoCount, uint32_t *deletedCount)
{
    FRESULT result;
    uint32_t writeIndex = 0;
    bool accessReady;
    bool allDeleted = true;

    if (deletedCount == NULL) {
        return false;
    }
    *deletedCount = 0;
    if ((selectedPhotos == NULL) || !g_galleryThumbnailCacheReady || (photoCount != g_galleryPhotoCount)) {
        return false;
    }
    accessReady = FsMcuAccessBegin();
    if (!accessReady) {
        return false;
    }

    for (uint32_t readIndex = 0; readIndex < photoCount; readIndex++) {
        char *path;
        uint16_t *thumbnail;
        bool keepPhoto = true;

        path = g_galleryPhotoPaths + (size_t)readIndex * GALLERY_PHOTO_PATH_SIZE;
        thumbnail = g_galleryThumbnailPixels + (size_t)readIndex * GALLERY_THUMBNAIL_PIXELS;
        if (selectedPhotos[readIndex] != 0) {
            result = f_unlink(path);
            if (result == FR_OK) {
                (*deletedCount)++;
                keepPhoto = false;
            } else {
                printf("gallery: photo delete failed path=%s\n", path);
                allDeleted = false;
            }
        }
        if (!keepPhoto) {
            continue;
        }
        if (writeIndex != readIndex) {
            memmove(g_galleryPhotoPaths + (size_t)writeIndex * GALLERY_PHOTO_PATH_SIZE, path, GALLERY_PHOTO_PATH_SIZE);
            memmove(g_galleryThumbnailPixels + (size_t)writeIndex * GALLERY_THUMBNAIL_PIXELS, thumbnail, GALLERY_THUMBNAIL_BYTES);
        }
        writeIndex++;
    }
    g_galleryPhotoCount = writeIndex;
    FsMcuAccessEnd();
    return allDeleted;
}

static bool GalleryBuildThumbnailCache(void)
{
    uint32_t photoCount;
    uint32_t loadedCount;
    size_t pathsSize;
    size_t thumbnailsSize;
    bool countReady;
    bool listReady;

    GalleryClearThumbnailCache();
    countReady = GalleryGetPhotoCount(&photoCount);
    if (!countReady) {
        return false;
    }
    if (photoCount == 0) {
        g_galleryThumbnailCacheReady = true;
        return true;
    }

    pathsSize = (size_t)photoCount * GALLERY_PHOTO_PATH_SIZE;
    thumbnailsSize = (size_t)photoCount * GALLERY_THUMBNAIL_BYTES;
    g_galleryPhotoPaths = EXT_MALLOC(pathsSize);
    g_galleryThumbnailPixels = EXT_MALLOC(thumbnailsSize);
    memset(g_galleryPhotoPaths, 0, pathsSize);
    memset(g_galleryThumbnailPixels, 0, thumbnailsSize);

    listReady = GalleryGetPhotoPathList(g_galleryPhotoPaths, photoCount, GALLERY_PHOTO_PATH_SIZE, &loadedCount);
    if (!listReady) {
        GalleryClearThumbnailCache();
        return false;
    }
    g_galleryPhotoCount = loadedCount;
    for (uint32_t photoIndex = 0; photoIndex < g_galleryPhotoCount; photoIndex++) {
        const char *path;
        uint16_t *thumbnail;
        bool decoded;

        path = g_galleryPhotoPaths + (size_t)photoIndex * GALLERY_PHOTO_PATH_SIZE;
        thumbnail = g_galleryThumbnailPixels + (size_t)photoIndex * GALLERY_THUMBNAIL_PIXELS;
        decoded = GalleryDecodeThumbnail(path, thumbnail);
        if (!decoded) {
            printf("gallery: thumbnail decode failed path=%s\n", path);
        }
    }
    g_galleryThumbnailCacheReady = true;
    return true;
}

static void GalleryClearThumbnailCache(void)
{
    EXT_FREE(g_galleryPhotoPaths);
    EXT_FREE(g_galleryThumbnailPixels);
    g_galleryPhotoPaths = NULL;
    g_galleryThumbnailPixels = NULL;
    g_galleryPhotoCount = 0;
    g_galleryThumbnailCacheReady = false;
}

static bool GalleryAddCachedPhoto(const GalleryPhoto_t *photo, const uint16_t *pixels, uint16_t width, uint16_t height, bool swapBytes)
{
    uint32_t oldCount;
    uint32_t newCount;
    size_t oldPathsSize;
    size_t oldThumbnailsSize;
    size_t pathLength;

    if (!g_galleryThumbnailCacheReady) {
        return false;
    }
    oldCount = g_galleryPhotoCount;
    newCount = oldCount + 1;
    oldPathsSize = (size_t)oldCount * GALLERY_PHOTO_PATH_SIZE;
    oldThumbnailsSize = (size_t)oldCount * GALLERY_THUMBNAIL_BYTES;

    g_galleryPhotoPaths = EXT_REALLOC(g_galleryPhotoPaths, (size_t)newCount * GALLERY_PHOTO_PATH_SIZE);
    g_galleryThumbnailPixels = EXT_REALLOC(g_galleryThumbnailPixels, (size_t)newCount * GALLERY_THUMBNAIL_BYTES);
    if (oldPathsSize > 0) {
        memmove(g_galleryPhotoPaths + GALLERY_PHOTO_PATH_SIZE, g_galleryPhotoPaths, oldPathsSize);
    }
    if (oldThumbnailsSize > 0) {
        memmove(g_galleryThumbnailPixels + GALLERY_THUMBNAIL_PIXELS, g_galleryThumbnailPixels, oldThumbnailsSize);
    }

    pathLength = strlen(photo->path) + 1;
    memcpy(g_galleryPhotoPaths, photo->path, pathLength);
    GalleryScaleRgb565(pixels, width, height, swapBytes, g_galleryThumbnailPixels);
    g_galleryPhotoCount = newCount;
    return true;
}

static bool GalleryDecodeThumbnail(const char *path, uint16_t *pixels)
{
    GalleryJpegReader_t reader = {0};
    FIL *file;
    JDEC *decoder;
    uint8_t *workBuffer;
    FRESULT fileResult;
    FRESULT closeResult;
    JRESULT prepareResult;
    JRESULT decodeResult;
    bool decoded;

    memset(pixels, 0, GALLERY_THUMBNAIL_BYTES);
    file = SRAM_MALLOC(sizeof(FIL));
    decoder = SRAM_MALLOC(sizeof(JDEC));
    workBuffer = SRAM_MALLOC(GALLERY_JPEG_WORK_BUFFER_SIZE);
    fileResult = f_open(file, path, FA_READ);
    if (fileResult != FR_OK) {
        SRAM_FREE(workBuffer);
        SRAM_FREE(decoder);
        SRAM_FREE(file);
        return false;
    }

    reader.file = file;
    reader.pixels = pixels;
    prepareResult = jd_prepare(decoder, GalleryJpegInput, workBuffer, GALLERY_JPEG_WORK_BUFFER_SIZE, &reader);
    if (prepareResult == JDR_OK) {
        reader.sourceWidth = decoder->width;
        reader.sourceHeight = decoder->height;
        decodeResult = jd_decomp(decoder, GalleryJpegOutput, 0);
        decoded = decodeResult == JDR_OK;
    } else {
        decoded = false;
    }

    closeResult = f_close(file);
    if (closeResult != FR_OK) {
        decoded = false;
    }
    SRAM_FREE(workBuffer);
    SRAM_FREE(decoder);
    SRAM_FREE(file);
    return decoded;
}

static size_t GalleryJpegInput(JDEC *decoder, uint8_t *buffer, size_t size)
{
    GalleryJpegReader_t *reader;
    FRESULT result;
    UINT bytesRead;
    FSIZE_t currentOffset;

    reader = decoder->device;
    if (buffer != NULL) {
        bytesRead = 0;
        result = f_read(reader->file, buffer, (UINT)size, &bytesRead);
        if (result != FR_OK) {
            return 0;
        }
        return bytesRead;
    }

    currentOffset = f_tell(reader->file);
    result = f_lseek(reader->file, currentOffset + size);
    if (result != FR_OK) {
        return 0;
    }
    return size;
}

static int GalleryJpegOutput(JDEC *decoder, void *bitmap, JRECT *rectangle)
{
    GalleryJpegReader_t *reader;
    const uint8_t *sourcePixels;
    uint32_t rectangleWidth;
    uint32_t destinationLeft;
    uint32_t destinationRight;
    uint32_t destinationTop;
    uint32_t destinationBottom;

    reader = decoder->device;
    sourcePixels = bitmap;
    rectangleWidth = (uint32_t)rectangle->right - rectangle->left + 1;
    destinationLeft = ((uint32_t)rectangle->left * GALLERY_THUMBNAIL_WIDTH + reader->sourceWidth - 1) / reader->sourceWidth;
    destinationRight = ((uint32_t)(rectangle->right + 1) * GALLERY_THUMBNAIL_WIDTH + reader->sourceWidth - 1) / reader->sourceWidth;
    destinationTop = ((uint32_t)rectangle->top * GALLERY_THUMBNAIL_HEIGHT + reader->sourceHeight - 1) / reader->sourceHeight;
    destinationBottom = ((uint32_t)(rectangle->bottom + 1) * GALLERY_THUMBNAIL_HEIGHT + reader->sourceHeight - 1) / reader->sourceHeight;

    for (uint32_t destinationY = destinationTop; destinationY < destinationBottom; destinationY++) {
        uint32_t sourceY = destinationY * reader->sourceHeight / GALLERY_THUMBNAIL_HEIGHT;

        for (uint32_t destinationX = destinationLeft; destinationX < destinationRight; destinationX++) {
            uint32_t sourceX = destinationX * reader->sourceWidth / GALLERY_THUMBNAIL_WIDTH;
            uint32_t sourceIndex = ((sourceY - rectangle->top) * rectangleWidth + sourceX - rectangle->left) * 3;
            uint8_t blue = sourcePixels[sourceIndex];
            uint8_t green = sourcePixels[sourceIndex + 1];
            uint8_t red = sourcePixels[sourceIndex + 2];

            reader->pixels[destinationY * GALLERY_THUMBNAIL_WIDTH + destinationX] = (uint16_t)(((uint16_t)(red & 0xf8) << 8) | ((uint16_t)(green & 0xfc) << 3) | (blue >> 3));
        }
    }
    return 1;
}

static void GalleryScaleRgb565(const uint16_t *source, uint16_t sourceWidth, uint16_t sourceHeight, bool swapBytes, uint16_t *destination)
{
    for (uint32_t destinationY = 0; destinationY < GALLERY_THUMBNAIL_HEIGHT; destinationY++) {
        uint32_t sourceY = destinationY * sourceHeight / GALLERY_THUMBNAIL_HEIGHT;

        for (uint32_t destinationX = 0; destinationX < GALLERY_THUMBNAIL_WIDTH; destinationX++) {
            uint32_t sourceX = destinationX * sourceWidth / GALLERY_THUMBNAIL_WIDTH;
            uint16_t pixel = source[sourceY * sourceWidth + sourceX];

            if (swapBytes) {
                pixel = (uint16_t)((pixel << 8) | (pixel >> 8));
            }
            destination[destinationY * GALLERY_THUMBNAIL_WIDTH + destinationX] = pixel;
        }
    }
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

static void GalleryInsertPhotoPath(char *paths, uint32_t *photoCount, uint32_t capacity, uint32_t pathStride, const char *path)
{
    uint32_t insertIndex;
    uint32_t oldCount;
    uint32_t moveCount;
    size_t pathLength;
    int compareResult;

    if (capacity == 0) {
        return;
    }

    oldCount = *photoCount;
    if (oldCount == capacity) {
        compareResult = strcmp(path, paths + (oldCount - 1) * pathStride);
        if (compareResult <= 0) {
            return;
        }
    }

    insertIndex = 0;
    while (insertIndex < oldCount) {
        compareResult = strcmp(path, paths + insertIndex * pathStride);
        if (compareResult > 0) {
            break;
        }
        insertIndex++;
    }
    if (insertIndex >= capacity) {
        return;
    }

    if (oldCount < capacity) {
        (*photoCount)++;
        moveCount = oldCount - insertIndex;
    } else {
        moveCount = capacity - insertIndex - 1;
    }
    if (moveCount > 0) {
        memmove(paths + (insertIndex + 1) * pathStride, paths + insertIndex * pathStride, moveCount * pathStride);
    }
    pathLength = strlen(path) + 1;
    memcpy(paths + insertIndex * pathStride, path, pathLength);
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
