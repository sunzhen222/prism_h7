#include "background_task.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "at_command.h"
#include "cmsis_os2.h"
#include "drv_i2s.h"
#include "drv_sd.h"
#include "drv_power_switch.h"
#include "ff.h"
#include "lock_screen.h"
#include "lora.h"
#include "main.h"
#include "minimp3.h"
#include "mqtt_chat.h"
#include "sd_card.h"
#include "ui_msg.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_msg.h"
#include "wifi_connect.h"

#define BACKGROUND_TASK_STACK_SIZE (32 * 1024)
#define MP3_INPUT_BUFFER_SIZE      8192
#define MP3_HEADER_SIZE            4
#define MP3_TRANSMIT_TIMEOUT       1000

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
static void RefreshWifiStatus(void);
static void ProcessWifiInput(void);
static void ProcessSdCard(void);
static void PlayMp3(const char *path);
static bool FillMp3Input(FIL *file, uint32_t *validBytes, bool *endOfFile);
static void ConsumeMp3Input(uint32_t *validBytes, uint32_t consumedBytes);
static uint16_t PrepareMp3Pcm(int sampleCount, int channelCount);

static osThreadId_t g_backgroundTaskId;
static osTimerId_t g_secondTickTimerId;
static bool g_sdInserted;
static StaticTask_t g_backgroundTaskControlBlock;
static uint8_t g_backgroundTaskStack[BACKGROUND_TASK_STACK_SIZE]    __attribute__((section(".axi_ram.background_stack"), aligned(32)));
static mp3dec_t g_mp3Decoder                                        __attribute__((section(".axi_ram.mp3_decoder"), aligned(32)));
static uint8_t g_mp3InputBuffer[MP3_INPUT_BUFFER_SIZE]              __attribute__((section(".axi_ram.mp3_input"), aligned(32)));
static mp3d_sample_t g_mp3PcmBuffer[MINIMP3_MAX_SAMPLES_PER_FRAME]  __attribute__((section(".axi_ram.mp3_pcm"), aligned(32)));

void CreateBackgroundTask(void)
{
    const osThreadAttr_t backgroundTaskAttributes = {
        .name = "BackgroundTask",
        .cb_mem = &g_backgroundTaskControlBlock,
        .cb_size = sizeof(g_backgroundTaskControlBlock),
        .stack_mem = g_backgroundTaskStack,
        .stack_size = sizeof(g_backgroundTaskStack),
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

bool SendBackgroundMp3Play(const char *path)
{
    uint32_t result;
    size_t pathLength;

    if (path == NULL) {
        return false;
    }

    pathLength = strlen(path) + 1;
    result = PubBufferMsg(BACKGROUND_MSG_PLAY_MP3, path,
                          (uint32_t)pathLength);
    return result == MSG_SUCCESS;
}

static void BackgroundTask(void *argument)
{
    Message_t message;

    (void)argument;
    SdCardAppInit();
    g_sdInserted = SdIsInserted();
    printf("device started\n");
    PowerSwitchSetWifi(true);
    osDelay(2000);
    AtCommandLock();
    SendAtCommand("ATE0");
    AtCommandUnlock();
    LockScreenInit();

    for (;;) {
        if (osMessageQueueGet(g_backgroundQueue, &message, NULL,
                              osWaitForever) != osOK) {
            continue;
        }

        switch (message.id) {
        case BACKGROUND_MSG_SECOND:
            HAL_GPIO_TogglePin(GPIOF, GPIO_PIN_6);
            ProcessSdCard();
            RefreshWifiStatus();
            ProcessWifiInput();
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
            ProcessAtCommand();
            break;

        case BACKGROUND_MSG_LOCK_SCREEN:
            LockScreen();
            break;

        case BACKGROUND_MSG_UNLOCK_SCREEN:
            UnlockScreen();
            break;

        case BACKGROUND_MSG_PLAY_MP3:
            if ((message.buffer != NULL) && (message.length > 1) &&
                    (message.buffer[message.length - 1] == '\0')) {
                PlayMp3((const char *)message.buffer);
            }
            break;

        default:
            break;
        }

        SRAM_FREE(message.buffer);
    }
}

static void SecondTickTimerFunc(void *argument)
{
    (void)argument;
    (void)PubValueMsg(BACKGROUND_MSG_SECOND, 0);
}

static void AsyncTimerFunc(void *argument)
{
    BackgroundAsync_t *async = argument;

    (void)PubBufferMsg(BACKGROUND_MSG_EXECUTE, async, sizeof(*async));
    (void)osTimerDelete(async->timer);
    SRAM_FREE(async);
}

static void RefreshWifiStatus(void)
{
    static uint32_t refreshTick;
    UiMsgWifiStatus_t wifiStatus = {0};
    WifiConnectInfo_t info = {0};

    refreshTick++;
    if ((refreshTick % 10) != 0) {
        return;
    }

    if (GetWifiConnectInfo(&info) && info.connected) {
        wifiStatus.connected = true;
        if (!GetWifiRssi(&wifiStatus.rssi)) {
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

    AtCommandLock();
    while (HasReceivedAtCommandData() &&
            GetReceivedAtCommand(received, 100)) {
        printf("wifi received:%s", received);
        (void)ProcessMqttChatAtCommand(received);
    }
    AtCommandUnlock();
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

static void PlayMp3(const char *path)
{
    FIL file;
    FRESULT fileResult;
    mp3dec_frame_info_t frameInfo;
    uint32_t validBytes = 0;
    uint32_t audioFreq = 0;
    uint32_t consumedBytes;
    uint16_t pcmSampleCount;
    int sampleCount;
    bool endOfFile = false;
    bool inputReady;
    bool audioReady;
    bool transmitOk;

    fileResult = f_open(&file, path, FA_READ);
    if (fileResult != FR_OK) {
        printf("mp3 open failed, path=%s, error=%u\n", path,
               (unsigned int)fileResult);
        return;
    }

    memset(&g_mp3Decoder, 0, sizeof(g_mp3Decoder));
    mp3dec_init(&g_mp3Decoder);
    printf("mp3 play started, path=%s\n", path);

    for (;;) {
        inputReady = FillMp3Input(&file, &validBytes, &endOfFile);
        if (!inputReady) {
            break;
        }
        if (validBytes == 0) {
            break;
        }

        memset(&frameInfo, 0, sizeof(frameInfo));
        sampleCount = mp3dec_decode_frame(&g_mp3Decoder,
                                          g_mp3InputBuffer,
                                          (int)validBytes,
                                          g_mp3PcmBuffer, &frameInfo);
        if (frameInfo.frame_bytes > 0) {
            consumedBytes = (uint32_t)frameInfo.frame_bytes;
            if ((sampleCount == 0) && !endOfFile &&
                    (consumedBytes >= validBytes) &&
                    (validBytes >= MP3_HEADER_SIZE)) {
                consumedBytes = validBytes - (MP3_HEADER_SIZE - 1);
            }
            ConsumeMp3Input(&validBytes, consumedBytes);
        } else if (endOfFile) {
            break;
        } else {
            ConsumeMp3Input(&validBytes, 1);
        }

        if (sampleCount == 0) {
            continue;
        }

        if ((frameInfo.channels < 1) || (frameInfo.channels > 2) ||
                (frameInfo.hz <= 0)) {
            printf("mp3 frame format invalid\n");
            break;
        }

        if (audioFreq != (uint32_t)frameInfo.hz) {
            audioReady = I2sSetAudioFreq((uint32_t)frameInfo.hz);
            if (!audioReady) {
                printf("mp3 i2s config failed, hz=%d\n", frameInfo.hz);
                break;
            }
            audioFreq = (uint32_t)frameInfo.hz;
        }

        pcmSampleCount = PrepareMp3Pcm(sampleCount, frameInfo.channels);
        transmitOk = I2sTransmit(g_mp3PcmBuffer, pcmSampleCount,
                                 MP3_TRANSMIT_TIMEOUT);
        if (!transmitOk) {
            printf("mp3 i2s transmit failed\n");
            break;
        }
    }

    fileResult = f_close(&file);
    if (fileResult != FR_OK) {
        printf("mp3 close failed, error=%u\n", (unsigned int)fileResult);
    }
    printf("mp3 play stopped, path=%s\n", path);
}

static bool FillMp3Input(FIL *file, uint32_t *validBytes, bool *endOfFile)
{
    FRESULT fileResult;
    UINT readBytes = 0;
    UINT readSize;

    if (*endOfFile || (*validBytes == MP3_INPUT_BUFFER_SIZE)) {
        return true;
    }

    readSize = (UINT)(MP3_INPUT_BUFFER_SIZE - *validBytes);
    fileResult = f_read(file, g_mp3InputBuffer + *validBytes, readSize,
                        &readBytes);
    if (fileResult != FR_OK) {
        printf("mp3 read failed, error=%u\n", (unsigned int)fileResult);
        return false;
    }

    *validBytes += readBytes;
    *endOfFile = readBytes < readSize;
    return true;
}

static void ConsumeMp3Input(uint32_t *validBytes, uint32_t consumedBytes)
{
    if (consumedBytes > *validBytes) {
        consumedBytes = *validBytes;
    }

    *validBytes -= consumedBytes;
    if (*validBytes > 0) {
        memmove(g_mp3InputBuffer, g_mp3InputBuffer + consumedBytes,
                *validBytes);
    }
}

static uint16_t PrepareMp3Pcm(int sampleCount, int channelCount)
{
    if (channelCount == 1) {
        for (int index = sampleCount - 1; index >= 0; index--) {
            mp3d_sample_t sample = g_mp3PcmBuffer[index];

            g_mp3PcmBuffer[index * 2] = sample;
            g_mp3PcmBuffer[index * 2 + 1] = sample;
        }
    }

    return (uint16_t)(sampleCount * 2);
}
