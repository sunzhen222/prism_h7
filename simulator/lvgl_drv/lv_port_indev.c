#include "lv_port_indev.h"

static bool g_touchPressed;
static int32_t g_touchX;
static int32_t g_touchY;

static void TouchpadRead(lv_indev_t *inputDevice, lv_indev_data_t *data)
{
    static int32_t lastX;
    static int32_t lastY;

    LV_UNUSED(inputDevice);
    if (g_touchPressed) {
        lastX = g_touchX;
        lastY = g_touchY;
        data->state = LV_INDEV_STATE_PR;
    } else {
        data->state = LV_INDEV_STATE_REL;
    }
    data->point.x = lastX;
    data->point.y = lastY;
}

void lv_port_indev_init(void)
{
    lv_indev_t *inputDevice;

    inputDevice = lv_indev_create();
    lv_indev_set_type(inputDevice, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(inputDevice, TouchpadRead);
}

void SetTouchPressed(bool pressed)
{
    g_touchPressed = pressed;
}

void SetTouchXY(int32_t x, int32_t y)
{
    g_touchX = x;
    g_touchY = y;
}
