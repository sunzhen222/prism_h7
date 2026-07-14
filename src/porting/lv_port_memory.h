#ifndef LV_PORT_MEMORY_H
#define LV_PORT_MEMORY_H

/* Dedicated allocations in the MCU's otherwise unused 128 KiB AXI SRAM. */
#define LVGL_MEMORY_POOL_BASE_ADDRESS 0x24000000UL
#define LVGL_MEMORY_POOL_SIZE         (64U * 1024U)

/* One independent RGB565 draw buffer, sized to 1/16 of the screen. */
#define LVGL_DRAW_BUFFER_BASE_ADDRESS 0x24010000UL
#define LVGL_DRAW_BUFFER_SIZE_BYTES   (320U * 480U * 2U / 16U)

#endif
