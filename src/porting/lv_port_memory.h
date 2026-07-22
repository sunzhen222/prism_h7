#ifndef LV_PORT_MEMORY_H
#define LV_PORT_MEMORY_H

#ifdef SIMULATOR
#define LVGL_MEMORY_POOL_BASE_ADDRESS 0
#define LVGL_MEMORY_POOL_SIZE         (4 * 1024 * 1024)
#else
/* Keep address zero away from TLSF's null sentinel and use the rest of ITCM. */
#define LVGL_MEMORY_POOL_BASE_ADDRESS 0x00000020
#define LVGL_MEMORY_POOL_SIZE         (64 * 1024 - 32)
#endif

/* One full-screen RGB565 draw buffer allocated from PSRAM. */
#define LVGL_DRAW_BUFFER_SIZE_BYTES (320 * 480 * 2)

#endif
