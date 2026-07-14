#include "lv_port_indev.h"

#include "lvgl.h"
#include "touch_task.h"

static void TouchRead(lv_indev_t *indev, lv_indev_data_t *data);

void LvPortIndevInit(void)
{
    lv_indev_t *indev = lv_indev_create();

    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, TouchRead);
}

static void TouchRead(lv_indev_t *indev, lv_indev_data_t *data)
{
    const TouchStatus_t *status = GetTouchStatus();

    (void)indev;
    data->state = status->touch ? LV_INDEV_STATE_PRESSED :
                  LV_INDEV_STATE_RELEASED;
    data->continue_reading = status->continueReading;
    data->point.x = status->x;
    data->point.y = status->y;
}
