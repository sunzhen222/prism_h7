#ifndef UI_FONT_H
#define UI_FONT_H

#include "lvgl.h"

void UiFontInit(void);
const lv_font_t *UiFontGetDefault(void);
bool UiFontIsChineseReady(void);
bool UiFontGb2312ToUnicode(uint16_t gb2312Code, uint32_t *codepoint);

#endif
