#include "lv_port_disp.h"

#include "drv_lcd.h"
#include "lv_port_memory.h"
#include "lvgl.h"

_Static_assert(LVGL_MEMORY_POOL_BASE_ADDRESS + LVGL_MEMORY_POOL_SIZE <=
               LVGL_DRAW_BUFFER_BASE_ADDRESS,
               "lvgl draw buffer overlaps the memory pool");
_Static_assert(LVGL_DRAW_BUFFER_BASE_ADDRESS + LVGL_DRAW_BUFFER_SIZE_BYTES <=
               0x24020000UL,
               "lvgl memory exceeds axi sram");

static void DispFlush(lv_display_t *display, const lv_area_t *area,
                      uint8_t *pixelMap);

void LvPortDispInit(void)
{
    lv_display_t *display;
    void *drawBuffer = (void *)LVGL_DRAW_BUFFER_BASE_ADDRESS;

    display = lv_display_create(LCD_DISPLAY_WIDTH, LCD_DISPLAY_HEIGHT);
    lv_display_set_flush_cb(display, DispFlush);
    lv_display_set_buffers(display, drawBuffer, NULL,
                           LVGL_DRAW_BUFFER_SIZE_BYTES,
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
}

static void DispFlush(lv_display_t *display, const lv_area_t *area,
                      uint8_t *pixelMap)
{
    LcdDraw((uint16_t)area->x1, (uint16_t)area->y1,
            (uint16_t)area->x2, (uint16_t)area->y2, pixelMap);
    lv_display_flush_ready(display);
}
