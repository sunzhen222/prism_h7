#include "page.h"

#include "images_declare.h"
#include "navigation_bar.h"
#include "ui_font.h"

#ifndef SIMULATOR
#include "uart_display_task.h"
#endif

static void ExtDisplayPageInit(void);
static void ExtDisplayPageDeinit(void);
static void ExtDisplayPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void ExtDisplayBackButtonEventHandler(lv_event_t *event);

Page_t g_extDisplayPage = {
    .init = ExtDisplayPageInit,
    .deinit = ExtDisplayPageDeinit,
    .msgHandler = ExtDisplayPageMsgHandler,
    .fullScreen = false,
};

static void ExtDisplayPageInit(void)
{
    NavigationBar_t navigationBar = {
        .leftImgSrc = &img_back,
        .leftBtnCb = ExtDisplayBackButtonEventHandler,
        .rightImgSrc = NULL,
        .rightBtnCb = NULL,
        .middleText = "Ext Display",
        .rightButton = NULL,
    };
    lv_obj_t *hint;

    CreateNavigationBar(&navigationBar);

    hint = lv_label_create(GetPageBackground());
    lv_label_set_text(hint, "Use UartDisplay.exe to send display data");
    lv_obj_set_width(hint, 260);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(hint, UiFontGetDefault(), 0);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(hint, LV_ALIGN_CENTER, 0, 0);

#ifndef SIMULATOR
    UartDisplaySetEnabled(true);
#endif
}

static void ExtDisplayPageDeinit(void)
{
#ifndef SIMULATOR
    UartDisplaySetEnabled(false);
#endif
}

static void ExtDisplayPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    (void)code;
    (void)data;
    (void)dataLen;
}

static void ExtDisplayBackButtonEventHandler(lv_event_t *event)
{
    lv_event_code_t eventCode;

    eventCode = lv_event_get_code(event);
    if (eventCode == LV_EVENT_CLICKED) {
        EnterPreviousPage();
    }
}
