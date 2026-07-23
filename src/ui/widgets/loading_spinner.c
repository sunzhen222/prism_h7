
#include "loading_spinner.h"
#include "ui_font.h"
#include "user_memory.h"

#define SPINNER_SIZE                44
#define SPINNER_ARC_WIDTH           4
#define SPINNER_ANIM_INTERVAL_MS    16
#define SPINNER_STEP_DEGREE         4
#define SPINNER_INCREASE_STEP       2

typedef struct {
    lv_obj_t *root;
    lv_obj_t *progressArc;
    lv_timer_t *animTimer;
    uint16_t angle;
    uint16_t length;
    bool lengthIncreasing;
} LoadingSpinnerValue_t;

static void SpinnerAnimTimerCb(lv_timer_t *timer);
static void SpinnerTimeoutCb(lv_timer_t *timer);
static void SpinnerDeleteEventCb(lv_event_t *e);


lv_obj_t *CreateLoadingSpinner(lv_obj_t *parent, uint32_t timeout, const char *text)
{
    lv_obj_t *bg;
    lv_obj_t *messageLabel;
    lv_obj_t *progressArc;
    lv_obj_t *screen;
    LoadingSpinnerValue_t *values;
    bool hasText;

    values = SRAM_MALLOC(sizeof(LoadingSpinnerValue_t));
    values->angle = 0;
    values->length = 70;
    values->lengthIncreasing = true;

    screen = lv_obj_get_screen(parent);
    bg = lv_obj_create(screen);
    lv_obj_set_size(bg, lv_pct(100), lv_pct(100));
    lv_obj_align(bg, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(bg, lv_color_hex(0x080A0F), 0);
    lv_obj_set_style_bg_opa(bg, LV_OPA_40, 0);
    lv_obj_set_style_radius(bg, 0, 0);
    lv_obj_set_style_border_width(bg, 0, 0);
    lv_obj_set_style_pad_all(bg, 0, 0);
    lv_obj_remove_flag(bg, LV_OBJ_FLAG_SCROLLABLE);

    if (text == NULL) {
        text = "";
    }
    hasText = text[0] != '\0';

    progressArc = lv_arc_create(bg);
    lv_obj_set_size(progressArc, SPINNER_SIZE, SPINNER_SIZE);
    if (hasText) {
        lv_obj_align(progressArc, LV_ALIGN_CENTER, 0, -20);
    } else {
        lv_obj_center(progressArc);
    }
    lv_obj_remove_style(progressArc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(progressArc, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_rotation(progressArc, values->angle);
    lv_arc_set_bg_angles(progressArc, 0, 360);
    lv_arc_set_start_angle(progressArc, 0);
    lv_arc_set_end_angle(progressArc, values->length);
    lv_obj_set_style_arc_width(progressArc, SPINNER_ARC_WIDTH, LV_PART_MAIN);
    lv_obj_set_style_arc_color(progressArc, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(progressArc, LV_OPA_10, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(progressArc, true, LV_PART_MAIN);
    lv_obj_set_style_arc_color(progressArc, lv_color_hex(0x55B8FF), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(progressArc, SPINNER_ARC_WIDTH, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(progressArc, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(progressArc, true, LV_PART_INDICATOR);

    messageLabel = lv_label_create(bg);
    lv_obj_set_width(messageLabel, lv_pct(86));
    lv_label_set_long_mode(messageLabel, LV_LABEL_LONG_WRAP);
    lv_label_set_text(messageLabel, text);
    lv_obj_set_style_text_align(messageLabel, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(messageLabel, lv_color_hex(0xE8EDF5), 0);
    lv_obj_set_style_text_opa(messageLabel, LV_OPA_90, 0);
    lv_obj_set_style_text_font(messageLabel, UiFontGetDefault(), 0);
    lv_obj_align(messageLabel, LV_ALIGN_CENTER, 0, 28);

    values->root = bg;
    values->progressArc = progressArc;

    values->animTimer = lv_timer_create(SpinnerAnimTimerCb, SPINNER_ANIM_INTERVAL_MS, values);
    lv_obj_set_user_data(bg, values);
    lv_obj_add_event_cb(bg, SpinnerDeleteEventCb, LV_EVENT_DELETE, NULL);

    if (timeout > 0) {
        lv_timer_t *timeoutTimer = lv_timer_create(SpinnerTimeoutCb, timeout, bg);
        lv_timer_set_repeat_count(timeoutTimer, 1);
    }

    return bg;
}

void DeleteLoadingSpinner(lv_obj_t *spinner)
{
    if (lv_obj_is_valid(spinner)) {
        LoadingSpinnerValue_t *values = lv_obj_get_user_data(spinner);
        if (values != NULL) {
            if (values->animTimer != NULL) {
                lv_timer_delete(values->animTimer);
                values->animTimer = NULL;
            }
            SRAM_FREE(values);
            lv_obj_set_user_data(spinner, NULL);
        }
        lv_obj_delete(spinner);
    }
}

static void SpinnerAnimTimerCb(lv_timer_t *timer)
{
    LoadingSpinnerValue_t *values = lv_timer_get_user_data(timer);

    values->angle += SPINNER_STEP_DEGREE;
    values->angle = values->angle % 360;

    if (values->lengthIncreasing) {
        values->length += SPINNER_INCREASE_STEP;
        if (values->length >= 290) {
            values->length = 290;
            values->lengthIncreasing = false;
        }
    } else {
        values->length -= SPINNER_INCREASE_STEP;
        if (values->length <= 70) {
            values->length = 70;
            values->lengthIncreasing = true;
        }
    }
    lv_arc_set_rotation(values->progressArc, values->angle);
    lv_arc_set_end_angle(values->progressArc, values->length);
}

static void SpinnerTimeoutCb(lv_timer_t *timer)
{
    lv_obj_t *obj = lv_timer_get_user_data(timer);

    if (lv_obj_is_valid(obj)) {
        lv_obj_delete(obj);
    }
}

static void SpinnerDeleteEventCb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    LoadingSpinnerValue_t *values = lv_obj_get_user_data(obj);

    if (values == NULL) {
        return;
    }

    if (values->animTimer != NULL) {
        lv_timer_delete(values->animTimer);
        values->animTimer = NULL;
    }
    SRAM_FREE(values);
    lv_obj_set_user_data(obj, NULL);
}

