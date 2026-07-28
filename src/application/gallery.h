#ifndef GALLERY_H
#define GALLERY_H

#include <stdbool.h>
#include <stdint.h>

#define GALLERY_PHOTO_PATH_SIZE 32
#define GALLERY_MAX_PHOTO_NUMBER 999999

typedef struct {
    uint32_t number;
    uint32_t fileSize;
    char path[GALLERY_PHOTO_PATH_SIZE];
} GalleryPhoto_t;

bool GalleryInit(void);
bool GalleryGetPhotoCount(uint32_t *photoCount);
/* Returns up to capacity photos, ordered from newest to oldest. */
bool GalleryGetPhotoList(GalleryPhoto_t *photos, uint32_t capacity, uint32_t *photoCount);
/* Photo names increase from photo_000001.jpg to photo_999999.jpg. */
bool GalleryGetNextPhotoNumber(uint32_t *photoNumber);
bool GallerySaveRgb565(const uint16_t *pixels, uint16_t width, uint16_t height, bool swapBytes, GalleryPhoto_t *photo);

#endif
