#include "drv_button.h"

#include <stdio.h>

#include "cmsis_os2.h"
#include "main.h"
#include "user_assert.h"
#include "user_utils.h"

#define BUTTON_GPIO            GPIOF
#define BUTTON_PIN             GPIO_PIN_5
#define BUTTON_TIMER_TICK_MS   10
#define BUTTON_SHORT_PRESS_MS  50
#define BUTTON_LONG_PRESS_MS   2000

static void ButtonTickTimerFunc(void *argument);

static osTimerId_t g_buttonTickTimer;
static volatile bool g_buttonTimerBusy;
static volatile uint32_t g_buttonPressTick;
static ButtonEventCallbackFunc_t g_shortPressEventCallback;
static ButtonEventCallbackFunc_t g_releaseEventCallback;
static ButtonEventCallbackFunc_t g_longPressEventCallback;

void ButtonInit(void)
{
    GPIO_InitTypeDef gpioInit = {0};

    g_buttonTickTimer = osTimerNew(ButtonTickTimerFunc, osTimerPeriodic,
                                   NULL, NULL);
    ASSERT(g_buttonTickTimer != NULL);

    __HAL_RCC_GPIOF_CLK_ENABLE();
    gpioInit.Pin = BUTTON_PIN;
    gpioInit.Mode = GPIO_MODE_IT_FALLING;
    gpioInit.Pull = GPIO_PULLUP;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(BUTTON_GPIO, &gpioInit);

    __HAL_GPIO_EXTI_CLEAR_IT(BUTTON_PIN);
    HAL_NVIC_SetPriority(EXTI9_5_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);
}

void RegisterButtonEvent(ButtonEventType_t event,
                         ButtonEventCallbackFunc_t callback)
{
    switch (event) {
    case BUTTON_EVENT_SHORT_PRESS:
        g_shortPressEventCallback = callback;
        break;

    case BUTTON_EVENT_LONG_PRESS:
        g_longPressEventCallback = callback;
        break;

    case BUTTON_EVENT_RELEASE:
        g_releaseEventCallback = callback;
        break;

    default:
        break;
    }
}

void ButtonIntHandler(void)
{
    if (!g_buttonTimerBusy) {
        g_buttonPressTick = 0;
        (void)osTimerStart(g_buttonTickTimer, BUTTON_TIMER_TICK_MS);
        g_buttonTimerBusy = true;
    }
}

bool ButtonPress(void)
{
    return HAL_GPIO_ReadPin(BUTTON_GPIO, BUTTON_PIN) == GPIO_PIN_RESET;
}

static void ButtonTickTimerFunc(void *argument)
{
    UNUSED(argument);
    g_buttonPressTick += BUTTON_TIMER_TICK_MS;
    if (!ButtonPress()) {
        (void)osTimerStop(g_buttonTickTimer);
        g_buttonTimerBusy = false;
        if ((g_buttonPressTick > BUTTON_SHORT_PRESS_MS)
                && (g_buttonPressTick < BUTTON_LONG_PRESS_MS)
                && (g_releaseEventCallback != NULL)) {
            g_releaseEventCallback();
        }
        g_buttonPressTick = 0;
    } else if (g_buttonPressTick == BUTTON_SHORT_PRESS_MS) {
        printf("short press event\n");
        if (g_shortPressEventCallback != NULL) {
            g_shortPressEventCallback();
        }
    } else if (g_buttonPressTick == BUTTON_LONG_PRESS_MS) {
        printf("long press event\n");
        if (g_longPressEventCallback != NULL) {
            g_longPressEventCallback();
        }
    }
}
