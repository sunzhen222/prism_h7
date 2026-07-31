#include "page.h"

#include <string.h>

#include "camera.h"
#include "pages_declare.h"
#include "play_music.h"
#include "ui_font.h"
#include "ui_msg_code.h"
#include "user_memory.h"
#include "user_msg.h"

#ifndef SIMULATOR
#include "qr_scanner.h"
#endif

typedef struct {
    lv_obj_t *resultOverlay;
} ScannerPageValues_t;

static void ScannerPageInit(void);
static void ScannerPageDeinit(void);
static void ScannerPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void ScannerCreateBaseUi(void);
static void ScannerShowResult(ScannerPageValues_t *values, const UiMsgQrResult_t *result);
static void ScannerConfirmHandler(lv_event_t *event);

Page_t g_scannerPage = {
    .init = ScannerPageInit,
    .deinit = ScannerPageDeinit,
    .msgHandler = ScannerPageMsgHandler,
    .fullScreen = false,
};

static void ScannerPageInit(void)
{
    ScannerPageValues_t *values;

    values = SRAM_MALLOC(sizeof(ScannerPageValues_t));
    memset(values, 0, sizeof(*values));
    lv_obj_set_user_data(GetPageBackground(), values);
    ScannerCreateBaseUi();

#ifndef SIMULATOR
    QrScannerStart();
    PubValueMsg(UI_MSG_CAMERA_START, CAMERA_MODE_SCANNER);
    PlayMusicPause();
#endif
}

static void ScannerPageDeinit(void)
{
    ScannerPageValues_t *values;

    values = lv_obj_get_user_data(GetPageBackground());
#ifndef SIMULATOR
    QrScannerStop();
    PubValueMsg(UI_MSG_CAMERA_STOP, 0);
#endif
    SRAM_FREE(values);
}

static void ScannerPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    ScannerPageValues_t *values;
    UiMsgQrResult_t *result;
    bool validResult;

    if (code != UI_MSG_CODE_QR_RESULT) {
        return;
    }

    validResult = (data != NULL) && (dataLen == sizeof(UiMsgQrResult_t));
    if (!validResult) {
        return;
    }

    result = data;
    validResult = (result->length <= UI_MSG_QR_TEXT_MAX_LENGTH) &&
                  (result->text[result->length] == '\0');
    if (!validResult) {
        return;
    }

    values = lv_obj_get_user_data(GetPageBackground());
    if (values->resultOverlay != NULL) {
        return;
    }

#ifndef SIMULATOR
    StopCamera();
#endif
    ScannerShowResult(values, result);
}

static void ScannerCreateBaseUi(void)
{
    lv_obj_t *title;
    lv_obj_t *hint;

    lv_obj_remove_flag(GetPageBackground(), LV_OBJ_FLAG_SCROLLABLE);

    title = lv_label_create(GetPageBackground());
    lv_label_set_text(title, "Scanner");
    lv_obj_set_style_text_font(title, UiFontGetDefault(), 0);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

    hint = lv_label_create(GetPageBackground());
#ifdef SIMULATOR
    lv_label_set_text(hint, "Camera scanning is available on device only");
#else
    lv_label_set_text(hint, "Keep the QR code and white border inside the frame");
#endif
    lv_obj_set_width(hint, 260);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(hint, UiFontGetDefault(), 0);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(hint);
}

static void ScannerShowResult(ScannerPageValues_t *values, const UiMsgQrResult_t *result)
{
    lv_obj_t *panel;
    lv_obj_t *title;
    lv_obj_t *content;
    lv_obj_t *label;
    lv_obj_t *button;
    lv_obj_t *buttonLabel;

    values->resultOverlay = lv_obj_create(GetPageBackground());
    lv_obj_set_size(values->resultOverlay, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(values->resultOverlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(values->resultOverlay, LV_OPA_60, 0);
    lv_obj_remove_flag(values->resultOverlay, LV_OBJ_FLAG_SCROLLABLE);

    panel = lv_obj_create(values->resultOverlay);
    lv_obj_set_size(panel, 280, 360);
    lv_obj_center(panel);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

    title = lv_label_create(panel);
    lv_label_set_text(title, "Scan result");
    lv_obj_set_style_text_font(title, UiFontGetDefault(), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 4);

    content = lv_obj_create(panel);
    lv_obj_set_size(content, 240, 250);
    lv_obj_align(content, LV_ALIGN_TOP_MID, 0, 38);
    lv_obj_add_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(content, LV_DIR_VER);

    label = lv_label_create(content);
    lv_label_set_text(label, result->text);
    lv_obj_set_width(label, 210);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(label, UiFontGetDefault(), 0);
    lv_obj_align(label, LV_ALIGN_TOP_LEFT, 0, 0);

    button = lv_button_create(panel);
    lv_obj_set_size(button, 72, 36);
    lv_obj_align(button, LV_ALIGN_BOTTOM_MID, 0, -6);
    lv_obj_add_event_cb(button, ScannerConfirmHandler, LV_EVENT_CLICKED, values);

    buttonLabel = lv_label_create(button);
    lv_label_set_text(buttonLabel, LV_SYMBOL_OK);
    lv_obj_center(buttonLabel);
}

static void ScannerConfirmHandler(lv_event_t *event)
{
    ScannerPageValues_t *values;
    lv_event_code_t code;

    code = lv_event_get_code(event);
    if (code != LV_EVENT_CLICKED) {
        return;
    }

    values = lv_event_get_user_data(event);
    if (values->resultOverlay != NULL) {
        lv_obj_delete(values->resultOverlay);
        values->resultOverlay = NULL;
    }

#ifndef SIMULATOR
    QrScannerResume();
    PubValueMsg(UI_MSG_CAMERA_START, CAMERA_MODE_SCANNER);
#endif
}
