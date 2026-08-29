#include "lock_screen.h"

#include "cmsis_os2.h"
#include "device_settings.h"
#include "drv_button.h"
#include "drv_lcd.h"
#include "drv_touch.h"
#include "uart_display_task.h"
#include "user_assert.h"
#include "user_msg.h"
#include "user_utils.h"
#include "camera.h"

#define LOCK_SCREEN_TICK_MS          1000
#define LOCK_SCREEN_TIME_MAX_SECONDS 3600

static void ReleaseHandler(void);
static void LockScreenTimerFunc(void *argument);

static osTimerId_t g_lockScreenTimer;
static volatile uint32_t g_lockScreenTick;
static bool g_screenLocked;

void LockScreenInit(void)
{
    RegisterButtonEvent(BUTTON_EVENT_RELEASE, ReleaseHandler);
    g_lockScreenTimer = osTimerNew(LockScreenTimerFunc, osTimerPeriodic,
                                   NULL, NULL);
    ASSERT(g_lockScreenTimer != NULL);
    g_lockScreenTick = 0;
    g_screenLocked = false;
    ASSERT(osTimerStart(g_lockScreenTimer, LOCK_SCREEN_TICK_MS) == osOK);
}

void ClearLockScreenTime(void)
{
    g_lockScreenTick = 0;
}

void LockScreen(void)
{
    bool touchWakeupEnabled;
    bool uartDisplayEnabled;

    uartDisplayEnabled = UartDisplayIsEnabled();
    if (g_screenLocked || uartDisplayEnabled) {
        return;
    }
    touchWakeupEnabled = DeviceSettingsGetTouchWakeupEnabled();
    if (!touchWakeupEnabled) {
        TouchOnOff(false);
    }
    osTimerStop(g_lockScreenTimer);
    ClearLockScreenTime();
    SetLcdBackLight(0);
    LcdClose(!touchWakeupEnabled);
    g_screenLocked = true;
}

void UnlockScreen(void)
{
    TouchOnOff(true);
    if (!g_screenLocked) {
        return;
    }
    ASSERT(osTimerStart(g_lockScreenTimer, LOCK_SCREEN_TICK_MS) == osOK);
    ClearLockScreenTime();
    LcdOpen();
    PubValueMsg(UI_MSG_REFRESH, 0);
    osDelay(50);
    SetLcdBackLight(DeviceSettingsGetBrightness());
    g_screenLocked = false;
}

bool IsScreenLocked(void)
{
    return g_screenLocked;
}

static void ReleaseHandler(void)
{
    if (CameraIsWorking()) {
        return;
    }
    if (g_screenLocked) {
        PubValueMsg(BACKGROUND_MSG_UNLOCK_SCREEN, 0);
    } else {
        PubValueMsg(BACKGROUND_MSG_LOCK_SCREEN, 0);
    }
}

static void LockScreenTimerFunc(void *argument)
{
    uint32_t lockScreenTime;
    uint32_t lockScreenTimeout;
    bool uartDisplayEnabled;

    UNUSED(argument);
    uartDisplayEnabled = UartDisplayIsEnabled();
    if (uartDisplayEnabled) {
        ClearLockScreenTime();
        return;
    }
    lockScreenTime = DeviceSettingsGetLockScreenTime();
    if (lockScreenTime > LOCK_SCREEN_TIME_MAX_SECONDS) {
        ClearLockScreenTime();
        return;
    }
    if (CameraIsWorking()) {
        ClearLockScreenTime();
        return;
    }

    g_lockScreenTick += LOCK_SCREEN_TICK_MS;
    lockScreenTimeout = lockScreenTime * LOCK_SCREEN_TICK_MS;
    if (g_lockScreenTick >= lockScreenTimeout) {
        g_lockScreenTick = 0;
        PubValueMsg(BACKGROUND_MSG_LOCK_SCREEN, 0);
    }
}
