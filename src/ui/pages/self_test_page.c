#include "page.h"

#include <string.h>
#include "hardware_self_test.h"
#include "hardware_version.h"
#include "images_declare.h"
#include "navigation_bar.h"
#include "status_bar.h"
#include "ui_font.h"
#include "user_memory.h"

static const char *g_selfTestNames[SELF_TEST_ITEM_COUNT] = {
    "Input Voltage", "NOR Flash", "PSRAM", "LoRa",
    "Wi-Fi", "Camera", "Microphone", "SD Card",
};
static const char *g_selfTestStates[] = {"Pending", "Testing", "Pass", "Fail", "Fail", "Fail", ""};
static const uint32_t g_selfTestColors[] = {0x8b95a5, 0x519cff, 0x25b894, 0xf06b76, 0xf06b76, 0xf06b76, 0x519cff};

typedef struct {
    lv_obj_t *summary;
    lv_obj_t *progress;
    lv_obj_t *states[SELF_TEST_ITEM_COUNT];
    lv_timer_t *timer;
    bool started;
    bool leaving;
} SelfTestPageValues_t;

static void SelfTestPageInit(void);
static void SelfTestPageDeinit(void);
static void SelfTestTimer(lv_timer_t *timer);
static void SelfTestBack(lv_event_t *event);

Page_t g_selfTestPage = {
    .init = SelfTestPageInit,
    .deinit = SelfTestPageDeinit,
    .fullScreen = false,
};

static void SelfTestPageInit(void)
{
    SelfTestPageValues_t *values = SRAM_MALLOC(sizeof(SelfTestPageValues_t));
    lv_obj_t *background = GetPageBackground();
    lv_obj_t *content;
    lv_obj_t *label;
    NavigationBar_t navigation = {
        .leftImgSrc = &img_back,
        .leftBtnCb = SelfTestBack,
        .middleText = "Self Test",
    };
    memset(values, 0, sizeof(*values));
    lv_obj_set_user_data(background, values);
    lv_obj_set_style_pad_all(background, 0, 0);
    lv_obj_set_style_border_width(background, 0, 0);
    CreateNavigationBar(&navigation);
    content = lv_obj_create(background);
    lv_obj_set_size(content, lv_pct(100), lv_display_get_vertical_resolution(NULL) - STATUS_BAR_HEIGHT - NAVIGATION_BAR_HEIGHT);
    lv_obj_set_pos(content, 0, NAVIGATION_BAR_HEIGHT);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 12, 0);
    lv_obj_set_style_pad_row(content, 10, 0);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_text_font(content, UiFontGetDefault(), 0);
    label = lv_label_create(content);
    lv_label_set_text_fmt(label, "Hardware: %s", GetHardwareVersionString());
    values->summary = lv_label_create(content);
    lv_obj_set_width(values->summary, lv_pct(100));
    lv_label_set_text(values->summary, "Preparing...");
    values->progress = lv_bar_create(content);
    lv_obj_set_size(values->progress, lv_pct(100), 5);
    lv_bar_set_range(values->progress, 0, SELF_TEST_ITEM_COUNT);
    for (uint32_t index = 0; index < SELF_TEST_ITEM_COUNT; index++) {
        lv_obj_t *row = lv_obj_create(content);
        lv_obj_set_size(row, lv_pct(100), 34);
        lv_obj_set_style_pad_all(row, 6, 0);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        label = lv_label_create(row);
        lv_label_set_text(label, g_selfTestNames[index]);
        lv_obj_align(label, LV_ALIGN_TOP_LEFT, 0, 0);
        values->states[index] = lv_label_create(row);
        lv_label_set_text(values->states[index], "Pending");
        lv_obj_align(values->states[index], LV_ALIGN_TOP_RIGHT, 0, 0);
    }
#ifndef SIMULATOR
    values->started = HardwareSelfTestStart();
#endif
    values->timer = lv_timer_create(SelfTestTimer, 100, values);
}

static void SelfTestPageDeinit(void)
{
    SelfTestPageValues_t *values = lv_obj_get_user_data(GetPageBackground());
#ifndef SIMULATOR
    if (values->started) {
        HardwareSelfTestCancel();
    }
#endif
    lv_timer_delete(values->timer);
    SRAM_FREE(values);
}

static void SelfTestBack(lv_event_t *event)
{
    SelfTestPageValues_t *values = lv_obj_get_user_data(GetPageBackground());
    lv_event_code_t code = lv_event_get_code(event);
    if (code != LV_EVENT_CLICKED) {
        return;
    }
    values->leaving = true;
#ifndef SIMULATOR
    if (values->started) {
        HardwareSelfTestCancel();
    }
#endif
}

static void SelfTestTimer(lv_timer_t *timer)
{
    SelfTestPageValues_t *values = lv_timer_get_user_data(timer);
    SelfTestSnapshot_t snapshot = {0};
    uint32_t counts[7] = {0};
    uint32_t completed;
#ifndef SIMULATOR
    HardwareSelfTestGetSnapshot(&snapshot);
    if (!values->started && !values->leaving && !snapshot.active) {
        values->started = HardwareSelfTestStart();
        HardwareSelfTestGetSnapshot(&snapshot);
    }
#else
    for (uint32_t index = 0; index < SELF_TEST_ITEM_COUNT; index++) {
        snapshot.items[index].state = SELF_TEST_UNKNOWN;
    }
#endif
    if (values->leaving && !snapshot.active) {
        EnterPreviousPage();
        return;
    }
    for (uint32_t index = 0; index < SELF_TEST_ITEM_COUNT; index++) {
        SelfTestResult_t *result = &snapshot.items[index];
        counts[result->state]++;
        lv_label_set_text(values->states[index], result->state == SELF_TEST_INFO ? result->reason : g_selfTestStates[result->state]);
        lv_obj_set_style_text_color(values->states[index], lv_color_hex(g_selfTestColors[result->state]), 0);
    }
    completed = SELF_TEST_ITEM_COUNT - counts[SELF_TEST_PENDING] - counts[SELF_TEST_RUNNING];
    lv_bar_set_value(values->progress, completed, LV_ANIM_OFF);
    lv_label_set_text_fmt(values->summary, "%s %lu/8\nPass %lu   Fail %lu", values->leaving ? "Stopping" : snapshot.active ? "Testing" : "Complete", (unsigned long)completed, (unsigned long)counts[SELF_TEST_PASS], (unsigned long)(counts[SELF_TEST_ERROR] + counts[SELF_TEST_SKIP] + counts[SELF_TEST_UNKNOWN]));
}
