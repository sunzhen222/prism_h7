#ifndef DRV_RNG_H
#define DRV_RNG_H

#include <stdbool.h>
#include <stddef.h>

void RngInit(void);
bool RngFill(void *data, size_t length);

#endif
