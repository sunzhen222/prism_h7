#ifndef USER_MEMORY_H
#define USER_MEMORY_H

#include <stddef.h>

void *SramMalloc(size_t size);
void SramFree(void *pointer);

#endif
