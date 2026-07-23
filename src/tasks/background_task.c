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
#include "play_music.h"
#include "sd_card.h"
#include "ui_msg.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_msg.h"
#include "wifi_connect.h"

#define BACKGROUND_TASK_STACK_SIZE (32 * 1024)
#define MP3_INPUT_BUFFER_SIZE      8192
#define MP3_INPUT_REFILL_THRESHOLD 4096
#define MP3_HEADER_SIZE            4
#define MP3_DMA_FRAMES_PER_HALF    3
#define MP3_DMA_HALF_SAMPLE_CAPACITY \
    (MINIMP3_MAX_SAMPLES_PER_FRAME * MP3_DMA_FRAMES_PER_HALF)
#define MP3_DMA_WAIT_TIMEOUT       1000
#define MP3_PROFILE_REPORT_FRAMES  200

typedef struct {
    BackgroundAsyncFunc_t func;
    void *inData;
    uint32_t inDataLen;
    uint32_t delay;
    osTimerId_t timer;
} BackgroundAsync_t;

typedef struct {
    uint64_t readCycles;
    uint64_t decodeCycles;
    uint64_t pcmCycles;
    uint64_t waitCycles;
    uint64_t audioUs;
    uint32_t startTick;
    uint32_t frameCount;
} Mp3Profile_t;

typedef struct {
    FIL *file;
    Mp3Profile_t *profile;
    uint32_t validBytes;
    uint32_t audioFreq;
    uint16_t frameSampleCount;
    bool endOfFile;
} Mp3Playback_t;

static void BackgroundTask(void *argument);
static void SecondTickTimerFunc(void *argument);
static void AsyncTimerFunc(void *argument);
static void RefreshWifiStatus(void);
static void ProcessWifiInput(void);
static void ProcessSdCard(void);
static void PlayMp3(const char *path);
static int FillMp3PcmHalf(Mp3Playback_t *playback,
                          mp3d_sample_t *pcmBuffer);
static int DecodeNextMp3Frame(Mp3Playback_t *playback,
                              mp3d_sample_t *pcmBuffer,
                              mp3dec_frame_info_t *frameInfo);
static bool FillMp3Input(FIL *file, uint32_t *validBytes, bool *endOfFile);
static void ConsumeMp3Input(uint32_t *validBytes, uint32_t consumedBytes);
static uint16_t PrepareMp3Pcm(mp3d_sample_t *pcmBuffer, int sampleCount,
                              int channelCount);
static bool WaitMp3Dma(Mp3Profile_t *profile);
static void ResetMp3Profile(Mp3Profile_t *profile);
static void PrintMp3Profile(Mp3Profile_t *profile, uint32_t audioFreq);

static osThreadId_t g_backgroundTaskId;
static osTimerId_t g_secondTickTimerId;
static bool g_sdInserted;
static volatile bool g_mp3PauseRequested;
static volatile bool g_mp3StopRequested;
static bool g_mp3DmaPaused;
static StaticTask_t g_backgroundTaskControlBlock;
static uint8_t g_backgroundTaskStack[BACKGROUND_TASK_STACK_SIZE]    __attribute__((section(".axi_ram.background_stack"), aligned(32)));
static mp3dec_t g_mp3Decoder                                        __attribute__((section(".axi_ram.mp3_decoder"), aligned(32)));
static uint8_t g_mp3InputBuffer[MP3_INPUT_BUFFER_SIZE]              __attribute__((section(".axi_ram.mp3_input"), aligned(32)));
static mp3d_sample_t g_mp3PcmBuffer[2][MP3_DMA_HALF_SAMPLE_CAPACITY] __attribute__((section(".d2_ram.mp3_pcm"), aligned(32)));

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

    g_mp3StopRequested = true;
    g_mp3PauseRequested = false;
    pathLength = strlen(path) + 1;
    result = PubBufferMsg(BACKGROUND_MSG_PLAY_MP3, path,
                          (uint32_t)pathLength);
    return result == MSG_SUCCESS;
}

void BackgroundMp3Pause(void)
{
    g_mp3PauseRequested = true;
}

void BackgroundMp3Resume(void)
{
    g_mp3PauseRequested = false;
}

void BackgroundMp3Stop(void)
{
    g_mp3StopRequested = true;
    g_mp3PauseRequested = false;
}

static void BackgroundTask(void *argument)
{
    Message_t message;

    (void)argument;
    PlayMusicInit();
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
    Mp3Profile_t profile;
    Mp3Playback_t playback = {
        .file = &file,
        .profile = &profile,
    };
    uint16_t dmaSampleCount;
    uint32_t nextHalf = 0;
    uint32_t otherHalf;
    int firstHalfFrames;
    int secondHalfFrames;
    int filledFrames;
    bool dmaStarted = false;
    bool dmaReady;
    bool waitOk;
    bool stopOk;
    bool playbackCompleted = false;

    g_mp3StopRequested = false;
    g_mp3PauseRequested = false;
    g_mp3DmaPaused = false;
    fileResult = f_open(&file, path, FA_READ);
    if (fileResult != FR_OK) {
        printf("mp3 open failed, path=%s, error=%u\n", path,
               (unsigned int)fileResult);
        return;
    }

    PlayMusicPlaybackStarted(path);

    memset(&g_mp3Decoder, 0, sizeof(g_mp3Decoder));
    mp3dec_init(&g_mp3Decoder);
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    printf("mp3 play started, path=%s\n", path);
    ResetMp3Profile(&profile);

    firstHalfFrames = FillMp3PcmHalf(&playback, g_mp3PcmBuffer[0]);
    if (firstHalfFrames <= 0) {
        goto playback_end;
    }

    secondHalfFrames = FillMp3PcmHalf(&playback, g_mp3PcmBuffer[1]);
    if (secondHalfFrames < 0) {
        goto playback_end;
    }

    dmaSampleCount = playback.frameSampleCount *
                     MP3_DMA_FRAMES_PER_HALF * 2;
    dmaReady = I2sStartDma(g_mp3PcmBuffer[0], dmaSampleCount);
    if (!dmaReady) {
        printf("mp3 i2s dma start failed\n");
        goto playback_end;
    }
    dmaStarted = true;

    if (secondHalfFrames < MP3_DMA_FRAMES_PER_HALF) {
        waitOk = WaitMp3Dma(&profile);
        if (waitOk && (secondHalfFrames > 0)) {
            memset(g_mp3PcmBuffer[0], 0, sizeof(g_mp3PcmBuffer[0]));
            I2sPrepareDmaBuffer(g_mp3PcmBuffer[0],
                                MP3_DMA_HALF_SAMPLE_CAPACITY);
            waitOk = WaitMp3Dma(&profile);
        }
        if (!waitOk) {
            printf("mp3 i2s dma wait failed\n");
        }
        playbackCompleted = waitOk && !g_mp3StopRequested;
        goto playback_end;
    }

    for (;;) {
        waitOk = WaitMp3Dma(&profile);
        if (!waitOk) {
            printf("mp3 i2s dma wait failed\n");
            break;
        }

        filledFrames = FillMp3PcmHalf(&playback,
                                      g_mp3PcmBuffer[nextHalf]);
        if (filledFrames < 0) {
            break;
        }

        if (filledFrames < MP3_DMA_FRAMES_PER_HALF) {
            if (filledFrames > 0) {
                waitOk = WaitMp3Dma(&profile);
                if (waitOk) {
                    otherHalf = nextHalf ^ 1;
                    memset(g_mp3PcmBuffer[otherHalf], 0,
                           sizeof(g_mp3PcmBuffer[otherHalf]));
                    I2sPrepareDmaBuffer(g_mp3PcmBuffer[otherHalf],
                                        MP3_DMA_HALF_SAMPLE_CAPACITY);
                    waitOk = WaitMp3Dma(&profile);
                }
            } else {
                waitOk = WaitMp3Dma(&profile);
            }
            if (!waitOk) {
                printf("mp3 i2s dma drain failed\n");
            }
            playbackCompleted = waitOk && !g_mp3StopRequested;
            break;
        }

        nextHalf ^= 1;
    }

playback_end:
    if (dmaStarted) {
        osDelay(1);
        stopOk = I2sStopDma();
        if (!stopOk) {
            printf("mp3 i2s dma stop failed\n");
        }
    }
    if (profile.frameCount > 0) {
        PrintMp3Profile(&profile, playback.audioFreq);
    }

    fileResult = f_close(&file);
    if (fileResult != FR_OK) {
        printf("mp3 close failed, error=%u\n", (unsigned int)fileResult);
    }
    printf("mp3 play stopped, path=%s\n", path);
    PlayMusicPlaybackStopped(path, playbackCompleted);
}

static int FillMp3PcmHalf(Mp3Playback_t *playback,
                          mp3d_sample_t *pcmBuffer)
{
    mp3dec_frame_info_t frameInfo;
    mp3d_sample_t *frameBuffer;
    uint32_t startCycles;
    uint32_t elapsedCycles;
    uint16_t pcmSampleCount;
    int sampleCount;
    int filledFrames = 0;
    bool audioReady;
    bool reportDue;

    memset(pcmBuffer, 0,
           MP3_DMA_HALF_SAMPLE_CAPACITY * sizeof(*pcmBuffer));

    while (filledFrames < MP3_DMA_FRAMES_PER_HALF) {
        frameBuffer = pcmBuffer +
                      filledFrames * playback->frameSampleCount;
        sampleCount = DecodeNextMp3Frame(playback, frameBuffer,
                                         &frameInfo);
        if (sampleCount <= 0) {
            if (sampleCount < 0) {
                return -1;
            }
            if (playback->frameSampleCount > 0) {
                I2sPrepareDmaBuffer(pcmBuffer,
                                    playback->frameSampleCount *
                                    MP3_DMA_FRAMES_PER_HALF);
            }
            return filledFrames;
        }

        if ((frameInfo.channels < 1) || (frameInfo.channels > 2) ||
                (frameInfo.hz <= 0)) {
            printf("mp3 frame format invalid\n");
            return -1;
        }

        if (playback->audioFreq == 0) {
            audioReady = I2sSetAudioFreq((uint32_t)frameInfo.hz);
            if (!audioReady) {
                printf("mp3 i2s config failed, hz=%d\n", frameInfo.hz);
                return -1;
            }
            playback->audioFreq = (uint32_t)frameInfo.hz;
        } else if (playback->audioFreq != (uint32_t)frameInfo.hz) {
            printf("mp3 sample rate changed, hz=%d\n", frameInfo.hz);
            return -1;
        }

        startCycles = DWT->CYCCNT;
        pcmSampleCount = PrepareMp3Pcm(frameBuffer, sampleCount,
                                       frameInfo.channels);
        elapsedCycles = DWT->CYCCNT - startCycles;
        playback->profile->pcmCycles += elapsedCycles;

        if (playback->frameSampleCount == 0) {
            playback->frameSampleCount = pcmSampleCount;
        } else if (playback->frameSampleCount != pcmSampleCount) {
            printf("mp3 frame sample count changed, samples=%u\n",
                   (unsigned int)pcmSampleCount);
            return -1;
        }

        playback->profile->audioUs +=
            ((uint64_t)sampleCount * 1000000) / (uint32_t)frameInfo.hz;
        playback->profile->frameCount++;
        filledFrames++;

        reportDue = playback->profile->frameCount >=
                    MP3_PROFILE_REPORT_FRAMES;
        if (reportDue) {
            PrintMp3Profile(playback->profile, playback->audioFreq);
            ResetMp3Profile(playback->profile);
        }
        osThreadYield();
    }

    I2sPrepareDmaBuffer(pcmBuffer,
                        playback->frameSampleCount *
                        MP3_DMA_FRAMES_PER_HALF);
    return filledFrames;
}

static int DecodeNextMp3Frame(Mp3Playback_t *playback,
                              mp3d_sample_t *pcmBuffer,
                              mp3dec_frame_info_t *frameInfo)
{
    uint32_t consumedBytes;
    uint32_t startCycles;
    uint32_t elapsedCycles;
    int sampleCount;
    bool inputReady;

    for (;;) {
        if (playback->validBytes < MP3_INPUT_REFILL_THRESHOLD) {
            startCycles = DWT->CYCCNT;
            inputReady = FillMp3Input(playback->file,
                                      &playback->validBytes,
                                      &playback->endOfFile);
            elapsedCycles = DWT->CYCCNT - startCycles;
            playback->profile->readCycles += elapsedCycles;
            if (!inputReady) {
                return -1;
            }
        }
        if (playback->validBytes == 0) {
            return 0;
        }

        memset(frameInfo, 0, sizeof(*frameInfo));
        startCycles = DWT->CYCCNT;
        sampleCount = mp3dec_decode_frame(&g_mp3Decoder,
                                          g_mp3InputBuffer,
                                          (int)playback->validBytes,
                                          pcmBuffer, frameInfo);
        elapsedCycles = DWT->CYCCNT - startCycles;
        playback->profile->decodeCycles += elapsedCycles;

        if (frameInfo->frame_bytes > 0) {
            consumedBytes = (uint32_t)frameInfo->frame_bytes;
            if ((sampleCount == 0) && !playback->endOfFile &&
                    (consumedBytes >= playback->validBytes) &&
                    (playback->validBytes >= MP3_HEADER_SIZE)) {
                consumedBytes = playback->validBytes -
                                (MP3_HEADER_SIZE - 1);
            }
            ConsumeMp3Input(&playback->validBytes, consumedBytes);
        } else if (playback->endOfFile) {
            return 0;
        } else {
            ConsumeMp3Input(&playback->validBytes, 1);
        }

        if (sampleCount > 0) {
            return sampleCount;
        }
    }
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

static uint16_t PrepareMp3Pcm(mp3d_sample_t *pcmBuffer, int sampleCount,
                              int channelCount)
{
    uint16_t outputSampleCount;
    uint8_t volume;

    if (channelCount == 1) {
        for (int index = sampleCount - 1; index >= 0; index--) {
            mp3d_sample_t sample = pcmBuffer[index];

            pcmBuffer[index * 2] = sample;
            pcmBuffer[index * 2 + 1] = sample;
        }
    }

    outputSampleCount = (uint16_t)(sampleCount * 2);
    volume = PlayMusicGetVolume();
    if (volume < 100) {
        for (uint16_t index = 0; index < outputSampleCount; index++) {
            int32_t scaledSample;

            scaledSample = (int32_t)pcmBuffer[index] * volume / 100;
            pcmBuffer[index] = (mp3d_sample_t)scaledSample;
        }
    }

    return outputSampleCount;
}

static bool WaitMp3Dma(Mp3Profile_t *profile)
{
    uint32_t startCycles;
    uint32_t elapsedCycles;
    bool waitOk;
    bool pauseOk;
    bool resumeOk;

    while (g_mp3PauseRequested && !g_mp3StopRequested) {
        if (!g_mp3DmaPaused) {
            pauseOk = I2sPauseDma();
            if (!pauseOk) {
                return false;
            }
            g_mp3DmaPaused = true;
        }
        osDelay(20);
    }
    if (g_mp3StopRequested) {
        return false;
    }
    if (g_mp3DmaPaused) {
        resumeOk = I2sResumeDma();
        if (!resumeOk) {
            return false;
        }
        g_mp3DmaPaused = false;
    }

    startCycles = DWT->CYCCNT;
    waitOk = I2sWaitDma(MP3_DMA_WAIT_TIMEOUT);
    elapsedCycles = DWT->CYCCNT - startCycles;
    profile->waitCycles += elapsedCycles;
    return waitOk;
}

static void ResetMp3Profile(Mp3Profile_t *profile)
{
    memset(profile, 0, sizeof(*profile));
    profile->startTick = HAL_GetTick();
}

static void PrintMp3Profile(Mp3Profile_t *profile, uint32_t audioFreq)
{
    uint32_t cyclesPerMs;
    uint32_t wallMs;
    uint32_t audioMs;
    uint32_t readMs;
    uint32_t decodeMs;
    uint32_t pcmMs;
    uint32_t waitMs;
    uint32_t measuredMs;
    uint32_t otherMs;
    uint32_t pacePercent;
    uint32_t readPercent;
    uint32_t decodePercent;
    uint32_t pcmPercent;
    uint32_t waitPercent;
    uint32_t otherPercent;

    cyclesPerMs = SystemCoreClock / 1000;
    wallMs = HAL_GetTick() - profile->startTick;
    audioMs = (uint32_t)(profile->audioUs / 1000);
    readMs = (uint32_t)(profile->readCycles / cyclesPerMs);
    decodeMs = (uint32_t)(profile->decodeCycles / cyclesPerMs);
    pcmMs = (uint32_t)(profile->pcmCycles / cyclesPerMs);
    waitMs = (uint32_t)(profile->waitCycles / cyclesPerMs);
    measuredMs = readMs + decodeMs + pcmMs + waitMs;
    otherMs = wallMs > measuredMs ? wallMs - measuredMs : 0;

    if (wallMs == 0) {
        wallMs = 1;
    }
    pacePercent = audioMs > 0 ? wallMs * 100 / audioMs : 0;
    readPercent = readMs * 100 / wallMs;
    decodePercent = decodeMs * 100 / wallMs;
    pcmPercent = pcmMs * 100 / wallMs;
    waitPercent = waitMs * 100 / wallMs;
    otherPercent = otherMs * 100 / wallMs;

    printf("mp3 perf: frames=%lu, hz=%lu, wall=%lu ms, audio=%lu ms, pace=%lu%%\n",
           (unsigned long)profile->frameCount, (unsigned long)audioFreq,
           (unsigned long)wallMs, (unsigned long)audioMs,
           (unsigned long)pacePercent);
    printf("mp3 perf: read=%lu ms/%lu%%, decode=%lu ms/%lu%%, pcm=%lu ms/%lu%%, wait=%lu ms/%lu%%, other=%lu ms/%lu%%\n",
           (unsigned long)readMs, (unsigned long)readPercent,
           (unsigned long)decodeMs, (unsigned long)decodePercent,
           (unsigned long)pcmMs, (unsigned long)pcmPercent,
           (unsigned long)waitMs, (unsigned long)waitPercent,
           (unsigned long)otherMs, (unsigned long)otherPercent);
}
