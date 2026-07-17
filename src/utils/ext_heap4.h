#ifndef EXT_HEAP4_H
#define EXT_HEAP4_H

#include <stddef.h>

void *ExtHeapMalloc(size_t size);
void ExtHeapFree(void *p);
void *ExtHeapRealloc(void *p, size_t size);
size_t ExtHeapGetFreeSize(void);
size_t ExtHeapGetMinimumEverFreeSize(void);

#endif
