#include "background_task.h"

#include <stdio.h>
#include <string.h>

#include "at_command.h"
#include "battery.h"
#include "cmsis_os2.h"
#include "drv_sd.h"
#include "drv_power_switch.h"
#include "lock_screen.h"
#include "lora.h"
#include "stm32h7xx_hal.h"
#include "mqtt_chat.h"
#include "qr_scanner.h"
#include "sd_card.h"
#include "ui_msg.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_msg.h"
#include "wifi_connect.h"

typedef struct {
    BackgroundAsyncFunc_t func;
    void *inData;
    uint32_t inDataLen;
    uint32_t delay;
    osTimerId_t timer;
} BackgroundAsync_t;

static void BackgroundTask(void *argument);
static void SecondTickTimerFunc(void *argument);
static void AsyncTimerFunc(void *argument);
static void PollWifiStatus(void);
static void RefreshWifiStatus(void);
static void ProcessWifiInput(void);
static void ProcessSdCard(void);
static osThreadId_t g_backgroundTaskId;
static osTimerId_t g_secondTickTimerId;
static bool g_sdInserted;

void CreateBackgroundTask(void)
{
    const osThreadAttr_t backgroundTaskAttributes = {
        .name = "BackgroundTask",
        .stack_size = 12 * 1024,
        .priority = osPriorityNormal,
    };

    g_backgroundTaskId = osThreadNew(BackgroundTask, NULL,
                                     &backgroundTaskAttributes);
    ASSERT(g_backgroundTaskId != NULL);

    g_secondTickTimerId = osTimerNew(SecondTickTimerFunc, osTimerPeriodic,
                                     NULL, NULL);
    ASSERT(g_secondTickTimerId != NULL);
    ASSERT(osTimerStart(g_secondTickTimerId, 1000) == osOK);
}

void AsyncExecute(BackgroundAsyncFunc_t func, const void *inData,
                  uint32_t inDataLen, uint32_t delay)
{
    BackgroundAsync_t *async = SRAM_MALLOC(sizeof(BackgroundAsync_t));

    memset(async, 0, sizeof(BackgroundAsync_t));
    async->func = func;
    if (inDataLen > 0) {
        async->inData = SRAM_MALLOC(inDataLen);
        memcpy(async->inData, inData, inDataLen);
        async->inDataLen = inDataLen;
    }
    async->delay = delay;
    async->timer = osTimerNew(AsyncTimerFunc, osTimerOnce, async, NULL);
    ASSERT(async->timer != NULL);
    ASSERT(osTimerStart(async->timer, delay > 0 ? delay : 1) == osOK);
}

bool InBackgroundTask(void)
{
    return osThreadGetId() == g_backgroundTaskId;
}

static void BackgroundTask(void *argument)
{
    Message_t message;

    (void)argument;
    SdCardAppInit();
    SendBatteryInfoToUi();
    g_sdInserted = SdIsInserted();
    printf("device started\n");
    PowerSwitchSetWifi(true);
    osDelay(2000);
    AtCommandLock();
    SendAtCommand("ATE0");
    AtCommandUnlock();
    LockScreenInit();

    for (;;) {
        if (osMessageQueueGet(g_backgroundQueue, &message, NULL, osWaitForever) != osOK) {
            continue;
        }

        switch (message.id) {
        case BACKGROUND_MSG_SECOND:
            ProcessSdCard();
            PollWifiStatus();
            break;

        case BACKGROUND_MSG_REFRESH_BATTERY:
            SendBatteryInfoToUi();
            break;

        case BACKGROUND_MSG_LORA_IRQ:
            LoraIrqHandler();
            break;

        case BACKGROUND_MSG_EXECUTE: {
            BackgroundAsync_t *async = (BackgroundAsync_t *)message.buffer;

            if ((async != NULL) && (message.length == sizeof(*async)) &&
                    (async->func != NULL)) {
                async->func(async->inData, async->inDataLen);
                SRAM_FREE(async->inData);
                async->inData = NULL;
            }
            break;
        }

        case BACKGROUND_MSG_AT_COMMAND:
            ProcessWifiInput();
            break;

        case BACKGROUND_MSG_LOCK_SCREEN:
            LockScreen();
            break;

        case BACKGROUND_MSG_UNLOCK_SCREEN:
            UnlockScreen();
            break;

        case BACKGROUND_MSG_QR_SCAN:
            QrScannerProcess();
            break;

        default:
            break;
        }

        SRAM_FREE(message.buffer);
    }
}

static void SecondTickTimerFunc(void *argument)
{
    static uint32_t secondCount;

    (void)argument;
    PubValueMsg(BACKGROUND_MSG_SECOND, 0);
    if ((secondCount % 60) == 0) {
        PubValueMsg(BACKGROUND_MSG_REFRESH_BATTERY, 0);
    }
    ++secondCount;
}

static void AsyncTimerFunc(void *argument)
{
    BackgroundAsync_t *async = argument;

    (void)PubBufferMsg(BACKGROUND_MSG_EXECUTE, async, sizeof(*async));
    (void)osTimerDelete(async->timer);
    SRAM_FREE(async);
}

static void PollWifiStatus(void)
{
    static uint32_t refreshTick;

    refreshTick++;
    if ((refreshTick != 1) && ((refreshTick % 10) != 0)) {
        return;
    }

    RefreshWifiStatus();
}

static void RefreshWifiStatus(void)
{
    UiMsgWifiStatus_t wifiStatus = {0};
    WifiConnectInfo_t info = {0};
    bool connected;
    bool rssiReady;

    connected = GetWifiConnectInfo(&info);
    if (connected && info.connected) {
        wifiStatus.connected = true;
        rssiReady = GetWifiRssi(&wifiStatus.rssi);
        if (!rssiReady) {
            wifiStatus.rssi = -127;
        }
    } else {
        wifiStatus.connected = false;
        wifiStatus.rssi = -127;
    }
    SendUiMsg(UI_MSG_CODE_WIFI, &wifiStatus, sizeof(wifiStatus));
}

static void ProcessWifiInput(void)
{
    char received[AT_COMMAND_MAX_LENGTH];
    bool hasData;
    bool receivedReady;
    bool wifiEvent = false;
    bool currentWifiEvent;

    AtCommandLock();
    AtCommandMessageHandled();
    for (;;) {
        hasData = HasReceivedAtCommandData();
        if (!hasData) {
            break;
        }

        receivedReady = GetReceivedAtCommand(received, 100);
        if (!receivedReady) {
            break;
        }

        printf("wifi received:%s", received);
        ProcessMqttChatAtCommand(received);
        currentWifiEvent = (strncmp(received, "+EVENT:WIFI", 11) == 0);
        if (currentWifiEvent) {
            wifiEvent = true;
        }
    }
    AtCommandUnlock();

    if (wifiEvent) {
        RefreshWifiStatus();
    }
}

static void ProcessSdCard(void)
{
    bool inserted;

    inserted = SdIsInserted();
    if (inserted == g_sdInserted) {
        return;
    }

    g_sdInserted = inserted;
    if (inserted) {
        SdCardAppInserted();
    } else {
        SdCardAppRemoved();
    }
}
