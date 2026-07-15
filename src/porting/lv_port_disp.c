#include "lv_port_disp.h"

#include "cmsis_os2.h"
#include "drv_lcd.h"
#include "drv_psram.h"
#include "lv_port_memory.h"
#include "lvgl.h"
#include "user_assert.h"

_Static_assert(LVGL_MEMORY_POOL_BASE_ADDRESS + LVGL_MEMORY_POOL_SIZE <=
               0x24020000UL,
               "lvgl memory pool exceeds axi sram");
_Static_assert(LVGL_DRAW_BUFFER_BASE_ADDRESS == PSRAM_BASE_ADDRESS,
               "lvgl draw buffer must start at psram base");
_Static_assert(LVGL_DRAW_BUFFER_BASE_ADDRESS + LVGL_DRAW_BUFFER_SIZE_BYTES * 2 <=
               PSRAM_BASE_ADDRESS + PSRAM_SIZE_BYTES,
               "lvgl draw buffer exceeds psram");

static void DispFlush(lv_display_t *display, const lv_area_t *area,
                      uint8_t *pixelMap);
static void DispFlushWait(lv_display_t *display);
static void DispFlushComplete(void *argument);

static osSemaphoreId_t g_displayFlushSemaphore;

void LvPortDispInit(void)
{
    lv_display_t *display;
    void *drawBuffer1 = (void *)LVGL_DRAW_BUFFER_BASE_ADDRESS;
    void *drawBuffer2 = (void *)(LVGL_DRAW_BUFFER_BASE_ADDRESS + LVGL_DRAW_BUFFER_SIZE_BYTES);


    g_displayFlushSemaphore = osSemaphoreNew(1U, 0U, NULL);
    ASSERT(g_displayFlushSemaphore != NULL);

    display = lv_display_create(LCD_DISPLAY_WIDTH, LCD_DISPLAY_HEIGHT);
    lv_display_set_flush_cb(display, DispFlush);
    lv_display_set_flush_wait_cb(display, DispFlushWait);
    lv_display_set_buffers(display, drawBuffer1, drawBuffer2,
                           LVGL_DRAW_BUFFER_SIZE_BYTES,
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
}

static void DispFlush(lv_display_t *display, const lv_area_t *area,
                      uint8_t *pixelMap)
{
    if (!LcdDrawDma((uint16_t)area->x1, (uint16_t)area->y1,
                    (uint16_t)area->x2, (uint16_t)area->y2, pixelMap,
                    DispFlushComplete, g_displayFlushSemaphore)) {
        lv_display_flush_ready(display);
    }
}

static void DispFlushWait(lv_display_t *display)
{
    (void)display;
    ASSERT(osSemaphoreAcquire(g_displayFlushSemaphore, osWaitForever) == osOK);
}

static void DispFlushComplete(void *argument)
{
    (void)osSemaphoreRelease((osSemaphoreId_t)argument);
}
