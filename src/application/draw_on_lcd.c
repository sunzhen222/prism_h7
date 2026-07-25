#include "draw_on_lcd.h"
#include "stdio.h"
#include "string.h"
#include "drv_lcd.h"
#include "assert.h"
#include "user_delay.h"
#include "math.h"
#include "stdlib.h"
#include "stdarg.h"
#include "cmsis_os2.h"
#include "user_memory.h"
#include "ui_image.h"

#define TEXT_LINE_GAP               3
#define DRAW_MAX_STRING_LEN         256
#define PAGE_MARGINS                15


void DrawImageOnLcd(uint16_t x, uint16_t y, const lv_img_dsc_t *imgDsc)
{
    const uint8_t *source;
    uint16_t *colors;
    uint32_t pixelCount;

    if ((imgDsc == NULL) || (imgDsc->data == NULL)) {
        return;
    }

    if (imgDsc->header.cf == LV_COLOR_FORMAT_RGB565) {
        LcdDraw(x, y, x + imgDsc->header.w - 1, y + imgDsc->header.h - 1,
                imgDsc->data);
        return;
    }

    if (imgDsc->header.cf != LV_COLOR_FORMAT_RGB888) {
        return;
    }

    pixelCount = imgDsc->header.w * imgDsc->header.h;
    colors = SRAM_MALLOC(pixelCount * sizeof(uint16_t));
    for (uint32_t row = 0; row < imgDsc->header.h; row++) {
        source = imgDsc->data + row * imgDsc->header.stride;
        for (uint32_t column = 0; column < imgDsc->header.w; column++) {
            uint32_t sourceOffset = column * 3;

            colors[row * imgDsc->header.w + column] =
                (uint16_t)(((source[sourceOffset + 2] & 0xF8) << 8)
                           | ((source[sourceOffset + 1] & 0xFC) << 3)
                           | ((source[sourceOffset] & 0xF8) >> 3));
        }
    }
    LcdDraw(x, y, x + imgDsc->header.w - 1, y + imgDsc->header.h - 1, colors);
    SRAM_FREE(colors);
}

extern const lv_img_dsc_t img_prism_h7_logo_dark;

void DrawBootLogoOnLcd(void)
{
    bool imageReady;

    imageReady = UiImageIsReady();
    if (imageReady) {
        DrawImageOnLcd(20, 200, &img_prism_h7_logo_dark);
    } else {
        printf("image package invalid\n");
        LcdClear(0xf800);
    }
    SetLcdBackLight(100);
    UserDelay(500);
}
