#include "page.h"

#include <string.h>

#include "images_declare.h"
#include "navigation_bar.h"
#include "rust_base64.h"
#include "ui_font.h"
#include "user_memory.h"

#define BASE64_INPUT_MAX         256
#define BASE64_OUTPUT_CAPACITY   (((BASE64_INPUT_MAX * 4 + 2) / 3) * 4 + 1)
#define BASE64_KEYBOARD_HEIGHT   160

typedef struct {
    lv_obj_t *content;
    lv_obj_t *input;
    lv_obj_t *output;
    lv_obj_t *keyboard;
    char encoded[BASE64_OUTPUT_CAPACITY];
} Base64PageValues_t;

static void Base64PageInit(void);
static void Base64PageDeinit(void);
static void BackButtonEventHandler(lv_event_t *event);
static void InputEventHandler(lv_event_t *event);
static void KeyboardEventHandler(lv_event_t *event);

Page_t g_base64Page = {
    .init = Base64PageInit,
    .deinit = Base64PageDeinit,
    .fullScreen = false,
};

static lv_obj_t *CreateTextBox(lv_obj_t *parent, const char *title, const char *placeholder)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_t *textBox;

    lv_label_set_text(label, title);
    lv_obj_set_style_text_color(label, lv_color_hex(0x94a3b8), 0);
    textBox = lv_textarea_create(parent);
    lv_obj_set_width(textBox, lv_pct(100));
    lv_obj_set_flex_grow(textBox, 1);
    lv_textarea_set_text(textBox, "");
    lv_textarea_set_placeholder_text(textBox, placeholder);
    lv_obj_set_style_radius(textBox, 10, 0);
    lv_obj_set_style_pad_all(textBox, 10, 0);
    lv_obj_set_style_bg_color(textBox, lv_color_hex(0x17202e), 0);
    lv_obj_set_style_bg_opa(textBox, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(textBox, 1, 0);
    lv_obj_set_style_border_color(textBox, lv_color_hex(0x334155), 0);
    lv_obj_set_style_border_color(textBox, lv_color_hex(0x60a5fa), LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(textBox, lv_color_hex(0xe2e8f0), 0);
    return textBox;
}

static void SetKeyboardVisible(Base64PageValues_t *values, bool visible)
{
    lv_obj_t *background = GetPageBackground();
    int32_t height = lv_obj_get_height(background) - NAVIGATION_BAR_HEIGHT;

    if (visible) {
        lv_obj_remove_flag(values->keyboard, LV_OBJ_FLAG_HIDDEN);
        lv_keyboard_set_textarea(values->keyboard, values->input);
        lv_obj_add_state(values->input, LV_STATE_FOCUSED);
        height -= BASE64_KEYBOARD_HEIGHT;
    } else {
        lv_keyboard_set_textarea(values->keyboard, NULL);
        lv_obj_add_flag(values->keyboard, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_state(values->input, LV_STATE_FOCUSED);
    }
    lv_obj_set_height(values->content, height);
}

static void Base64PageInit(void)
{
    Base64PageValues_t *values = SRAM_MALLOC(sizeof(Base64PageValues_t));
    lv_obj_t *background = GetPageBackground();
    NavigationBar_t navigationBar = {
        .leftImgSrc = &img_back,
        .leftBtnCb = BackButtonEventHandler,
        .middleText = "Base64",
    };

    memset(values, 0, sizeof(Base64PageValues_t));
    lv_obj_set_user_data(background, values);
    lv_obj_set_style_pad_all(background, 0, 0);
    lv_obj_set_style_border_width(background, 0, 0);
    lv_obj_set_style_bg_color(background, lv_color_hex(0x0f1722), 0);
    lv_obj_remove_flag(background, LV_OBJ_FLAG_SCROLLABLE);
    CreateNavigationBar(&navigationBar);

    values->content = lv_obj_create(background);
    lv_obj_set_width(values->content, lv_pct(100));
    lv_obj_set_pos(values->content, 0, NAVIGATION_BAR_HEIGHT);
    lv_obj_set_style_bg_opa(values->content, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(values->content, 0, 0);
    lv_obj_set_style_pad_all(values->content, 12, 0);
    lv_obj_set_style_pad_row(values->content, 8, 0);
    lv_obj_set_style_text_font(values->content, UiFontGetDefault(), 0);
    lv_obj_set_flex_flow(values->content, LV_FLEX_FLOW_COLUMN);
    lv_obj_remove_flag(values->content, LV_OBJ_FLAG_SCROLLABLE);
    values->input = CreateTextBox(values->content, "Input", "Type something...");
    lv_textarea_set_max_length(values->input, BASE64_INPUT_MAX);
    values->output = CreateTextBox(values->content, "Base64 output", "Encoded text appears here");
    lv_obj_remove_flag(values->output, LV_OBJ_FLAG_CLICK_FOCUSABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_opa(values->output, LV_OPA_TRANSP, LV_PART_CURSOR);
    lv_obj_set_style_text_color(values->output, lv_color_hex(0x93c5fd), 0);

    values->keyboard = lv_keyboard_create(background);
    lv_obj_set_size(values->keyboard, lv_pct(100), BASE64_KEYBOARD_HEIGHT);
    lv_obj_align(values->keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_remove_flag(values->keyboard, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_keyboard_set_mode(values->keyboard, LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_obj_add_event_cb(values->keyboard, KeyboardEventHandler, LV_EVENT_READY, values);
    lv_obj_add_event_cb(values->keyboard, KeyboardEventHandler, LV_EVENT_CANCEL, values);
    lv_obj_add_event_cb(values->input, InputEventHandler, LV_EVENT_VALUE_CHANGED, values);
    lv_obj_add_event_cb(values->input, InputEventHandler, LV_EVENT_CLICKED, values);
    lv_obj_update_layout(background);
    SetKeyboardVisible(values, true);
}

static void Base64PageDeinit(void)
{
    Base64PageValues_t *values = lv_obj_get_user_data(GetPageBackground());

    lv_keyboard_set_textarea(values->keyboard, NULL);
    SRAM_FREE(values);
}

static void BackButtonEventHandler(lv_event_t *event)
{
    LV_UNUSED(event);
    EnterPreviousPage();
}

static void InputEventHandler(lv_event_t *event)
{
    Base64PageValues_t *values = lv_event_get_user_data(event);
    lv_event_code_t code = lv_event_get_code(event);
    const char *input;
    size_t inputLength;
    intptr_t outputLength;

    if (code == LV_EVENT_CLICKED) {
        SetKeyboardVisible(values, true);
        return;
    }

    input = lv_textarea_get_text(values->input);
    inputLength = strlen(input);
    /* LVGL limits characters; reserve four UTF-8 bytes per input character. */
    outputLength = RustBase64Encode((const uint8_t *)input, inputLength, (uint8_t *)values->encoded, sizeof(values->encoded) - 1);
    if (outputLength < 0) {
        lv_textarea_set_text(values->output, "encoding failed");
        return;
    }
    values->encoded[outputLength] = '\0';
    lv_textarea_set_text(values->output, values->encoded);
    lv_textarea_set_cursor_pos(values->output, 0);
}

static void KeyboardEventHandler(lv_event_t *event)
{
    Base64PageValues_t *values = lv_event_get_user_data(event);

    SetKeyboardVisible(values, false);
}
