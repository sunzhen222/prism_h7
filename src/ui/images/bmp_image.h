#ifndef BMP_IMAGE_H
#define BMP_IMAGE_H

#include <stdbool.h>
#include <stdint.h>

bool BmpLoadCenteredRgb565A8(const char *path, uint16_t outputWidth,
                             uint16_t outputHeight, uint8_t *outputData);

#endif
