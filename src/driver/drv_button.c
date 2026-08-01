#include "drv_button.h"

#include <stdio.h>

#include "cmsis_os2.h"
#include "stm32h7xx_hal.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_utils.h"

#define BUTTON_GPIO            GPIOF
#define BUTTON_PIN             GPIO_PIN_5
#define BUTTON_TIMER_TICK_MS   10
#define BUTTON_SHORT_PRESS_MS  50
#define BUTTON_LONG_PRESS_MS   2000

static void ButtonTickTimerFunc(void *argument);
static void CallButtonEventCallbacks(ButtonEventType_t event);

typedef struct ButtonEventCallbackNode_t {
    ButtonEventType_t event;
    ButtonEventCallbackFunc_t callback;
    struct ButtonEventCallbackNode_t *next;
} ButtonEventCallbackNode_t;

static osTimerId_t g_buttonTickTimer;
static volatile bool g_buttonTimerBusy;
static volatile uint32_t g_buttonPressTick;
static ButtonEventCallbackNode_t *g_buttonEventCallbackHead;
static ButtonEventCallbackNode_t *g_buttonEventCallbackTail;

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
    ButtonEventCallbackNode_t *node;

    if (callback == NULL) {
        return;
    }

    switch (event) {
    case BUTTON_EVENT_SHORT_PRESS:
    case BUTTON_EVENT_LONG_PRESS:
    case BUTTON_EVENT_RELEASE:
        break;

    default:
        return;
    }

    node = SRAM_MALLOC(sizeof(ButtonEventCallbackNode_t));
    node->event = event;
    node->callback = callback;
    node->next = NULL;

    if (g_buttonEventCallbackTail == NULL) {
        g_buttonEventCallbackHead = node;
    } else {
        g_buttonEventCallbackTail->next = node;
    }
    g_buttonEventCallbackTail = node;
}

void ButtonIntHandler(void)
{
    if (!g_buttonTimerBusy) {
        g_buttonPressTick = 0;
        osTimerStart(g_buttonTickTimer, BUTTON_TIMER_TICK_MS);
        g_buttonTimerBusy = true;
    }
}

bool ButtonPress(void)
{
    return HAL_GPIO_ReadPin(BUTTON_GPIO, BUTTON_PIN) == GPIO_PIN_RESET;
}

static void ButtonTickTimerFunc(void *argument)
{
    bool buttonPressed;

    UNUSED(argument);
    g_buttonPressTick += BUTTON_TIMER_TICK_MS;
    buttonPressed = ButtonPress();
    if (!buttonPressed) {
        osTimerStop(g_buttonTickTimer);
        g_buttonTimerBusy = false;
        if ((g_buttonPressTick > BUTTON_SHORT_PRESS_MS)
                && (g_buttonPressTick < BUTTON_LONG_PRESS_MS)) {
            CallButtonEventCallbacks(BUTTON_EVENT_RELEASE);
        }
        g_buttonPressTick = 0;
    } else if (g_buttonPressTick == BUTTON_SHORT_PRESS_MS) {
        printf("short press event\n");
        CallButtonEventCallbacks(BUTTON_EVENT_SHORT_PRESS);
    } else if (g_buttonPressTick == BUTTON_LONG_PRESS_MS) {
        printf("long press event\n");
        CallButtonEventCallbacks(BUTTON_EVENT_LONG_PRESS);
    }
}

static void CallButtonEventCallbacks(ButtonEventType_t event)
{
    ButtonEventCallbackNode_t *node;
    ButtonEventCallbackNode_t *lastNode;
    ButtonEventCallbackNode_t *nextNode;

    node = g_buttonEventCallbackHead;
    lastNode = g_buttonEventCallbackTail;
    while (node != NULL) {
        nextNode = node->next;
        if (node->event == event) {
            node->callback();
        }
        if (node == lastNode) {
            node = NULL;
        } else {
            node = nextNode;
        }
    }
}
