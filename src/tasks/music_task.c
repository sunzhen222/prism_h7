#include "music_task.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "cmsis_os2.h"
#include "drv_i2s.h"
#include "ff.h"
#include "main.h"
#include "minimp3.h"
#include "play_music.h"
#include "user_assert.h"

#define MUSIC_TASK_STACK_SIZE      (32 * 1024)
#define MUSIC_EVENT_IDLE           0x01
#define MP3_INPUT_BUFFER_SIZE      8192
#define MP3_INPUT_REFILL_THRESHOLD 4096
#define MP3_HEADER_SIZE            4
#define MP3_DMA_FRAMES_PER_HALF    3
#define MP3_DMA_HALF_SAMPLE_CAPACITY \
    (MINIMP3_MAX_SAMPLES_PER_FRAME * MP3_DMA_FRAMES_PER_HALF)
#define MP3_DMA_WAIT_TIMEOUT       1000
#define MP3_PROFILE_REPORT_FRAMES  200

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

typedef struct {
    uint32_t version;
    uint32_t elapsedSeconds;
    uint32_t fileOffset;
    char path[PLAY_MUSIC_PATH_LENGTH];
} MusicCommand_t;

static void MusicTask(void *argument);
static void PlayMp3(const char *path, uint32_t elapsedSeconds,
                    uint32_t fileOffset);
static int FillMp3PcmHalf(Mp3Playback_t *playback,
                          mp3d_sample_t *pcmBuffer);
static int DecodeNextMp3Frame(Mp3Playback_t *playback,
                              mp3d_sample_t *pcmBuffer,
                              mp3dec_frame_info_t *frameInfo);
static bool FillMp3Input(FIL *file, uint32_t *validBytes, bool *endOfFile);
static void ConsumeMp3Input(uint32_t *validBytes, uint32_t consumedBytes);
static uint16_t PrepareMp3Pcm(mp3d_sample_t *pcmBuffer, int sampleCount,
                              int channelCount);
static bool WaitMp3Dma(Mp3Profile_t *profile, uint32_t *freeHalf);
static void ResetMp3Profile(Mp3Profile_t *profile);
static void PrintMp3Profile(Mp3Profile_t *profile, uint32_t audioFreq);

static osThreadId_t g_musicTaskId;
static osMessageQueueId_t g_musicQueue;
static osEventFlagsId_t g_musicEventFlags;
static osMutexId_t g_musicControlMutex;
static uint32_t g_musicCommandVersion;
static volatile bool g_mp3PauseRequested;
static volatile bool g_mp3StopRequested;
static bool g_mp3DmaPaused;
static StaticTask_t g_musicTaskControlBlock;
static uint8_t g_musicTaskStack[MUSIC_TASK_STACK_SIZE]               __attribute__((section(".axi_ram.music_stack"), aligned(32)));
static mp3dec_t g_mp3Decoder                                        __attribute__((section(".axi_ram.mp3_decoder"), aligned(32)));
static uint8_t g_mp3InputBuffer[MP3_INPUT_BUFFER_SIZE]              __attribute__((section(".axi_ram.mp3_input"), aligned(32)));
static mp3d_sample_t g_mp3PcmBuffer[2][MP3_DMA_HALF_SAMPLE_CAPACITY] __attribute__((section(".d2_ram.mp3_pcm"), aligned(32)));

void CreateMusicTask(void)
{
    const osThreadAttr_t musicTaskAttributes = {
        .name = "MusicTask",
        .cb_mem = &g_musicTaskControlBlock,
        .cb_size = sizeof(g_musicTaskControlBlock),
        .stack_mem = g_musicTaskStack,
        .stack_size = sizeof(g_musicTaskStack),
        .priority = osPriorityAboveNormal,
    };

    PlayMusicInit();
    g_musicQueue = osMessageQueueNew(1, sizeof(MusicCommand_t), NULL);
    ASSERT(g_musicQueue != NULL);
    g_musicEventFlags = osEventFlagsNew(NULL);
    ASSERT(g_musicEventFlags != NULL);
    g_musicControlMutex = osMutexNew(NULL);
    ASSERT(g_musicControlMutex != NULL);
    osEventFlagsSet(g_musicEventFlags, MUSIC_EVENT_IDLE);

    g_musicTaskId = osThreadNew(MusicTask, NULL, &musicTaskAttributes);
    ASSERT(g_musicTaskId != NULL);
}

bool MusicTaskPlay(const char *path)
{
    return MusicTaskPlayFrom(path, 0, 0);
}

bool MusicTaskPlayFrom(const char *path, uint32_t elapsedSeconds,
                       uint32_t fileOffset)
{
    MusicCommand_t command;
    osStatus_t status;
    size_t pathLength;

    if (path == NULL) {
        return false;
    }

    pathLength = strlen(path);
    if (pathLength >= sizeof(command.path)) {
        return false;
    }

    status = osMutexAcquire(g_musicControlMutex, osWaitForever);
    if (status != osOK) {
        return false;
    }

    g_musicCommandVersion++;
    g_mp3StopRequested = true;
    g_mp3PauseRequested = false;
    osMessageQueueReset(g_musicQueue);

    command.version = g_musicCommandVersion;
    command.elapsedSeconds = elapsedSeconds;
    command.fileOffset = fileOffset;
    memcpy(command.path, path, pathLength + 1);
    status = osMessageQueuePut(g_musicQueue, &command, 0, 0);
    osMutexRelease(g_musicControlMutex);
    return status == osOK;
}

void MusicTaskPause(void)
{
    g_mp3PauseRequested = true;
}

void MusicTaskResume(void)
{
    g_mp3PauseRequested = false;
}

void MusicTaskStop(void)
{
    osStatus_t status;

    status = osMutexAcquire(g_musicControlMutex, osWaitForever);
    if (status != osOK) {
        return;
    }

    g_musicCommandVersion++;
    g_mp3StopRequested = true;
    g_mp3PauseRequested = false;
    osMessageQueueReset(g_musicQueue);
    osMutexRelease(g_musicControlMutex);
}

bool MusicTaskStopAndWait(uint32_t timeout)
{
    uint32_t flags;

    MusicTaskStop();
    flags = osEventFlagsWait(g_musicEventFlags, MUSIC_EVENT_IDLE,
                             osFlagsWaitAny | osFlagsNoClear, timeout);
    return (flags & osFlagsError) == 0;
}

static void MusicTask(void *argument)
{
    MusicCommand_t command;
    osStatus_t status;
    bool commandCurrent;

    (void)argument;

    for (;;) {
        status = osMessageQueueGet(g_musicQueue, &command, NULL,
                                   osWaitForever);
        if (status != osOK) {
            continue;
        }

        osEventFlagsClear(g_musicEventFlags, MUSIC_EVENT_IDLE);
        status = osMutexAcquire(g_musicControlMutex, osWaitForever);
        if (status != osOK) {
            osEventFlagsSet(g_musicEventFlags, MUSIC_EVENT_IDLE);
            continue;
        }

        g_mp3StopRequested = false;
        g_mp3PauseRequested = false;
        g_mp3DmaPaused = false;
        commandCurrent = command.version == g_musicCommandVersion;
        osMutexRelease(g_musicControlMutex);

        if (commandCurrent) {
            PlayMp3(command.path, command.elapsedSeconds,
                    command.fileOffset);
        }

        osEventFlagsSet(g_musicEventFlags, MUSIC_EVENT_IDLE);
    }
}

static void PlayMp3(const char *path, uint32_t elapsedSeconds,
                    uint32_t fileOffset)
{
    FIL file;
    FRESULT fileResult;
    Mp3Profile_t profile;
    Mp3Playback_t playback = {
        .file = &file,
        .profile = &profile,
    };
    uint16_t dmaSampleCount;
    uint32_t freeHalf;
    int firstHalfFrames;
    int secondHalfFrames;
    int filledFrames;
    bool dmaStarted = false;
    bool dmaReady;
    bool waitOk;
    bool stopOk;
    bool playbackCompleted = false;

    fileResult = f_open(&file, path, FA_READ);
    if (fileResult != FR_OK) {
        printf("mp3 open failed, path=%s, error=%u\n", path,
               (unsigned int)fileResult);
        return;
    }

    if (fileOffset > 0) {
        fileResult = f_lseek(&file, fileOffset);
        if (fileResult != FR_OK) {
            printf("mp3 seek failed, error=%u\n",
                   (unsigned int)fileResult);
            f_close(&file);
            return;
        }
    }

    PlayMusicPlaybackStarted(path, elapsedSeconds);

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
        waitOk = WaitMp3Dma(&profile, &freeHalf);
        if (waitOk && (secondHalfFrames > 0)) {
            memset(g_mp3PcmBuffer[freeHalf], 0,
                   sizeof(g_mp3PcmBuffer[freeHalf]));
            I2sPrepareDmaBuffer(g_mp3PcmBuffer[freeHalf],
                                MP3_DMA_HALF_SAMPLE_CAPACITY);
            waitOk = WaitMp3Dma(&profile, &freeHalf);
        }
        if (!waitOk) {
            printf("mp3 i2s dma wait failed\n");
        }
        playbackCompleted = waitOk && !g_mp3StopRequested;
        goto playback_end;
    }

    for (;;) {
        waitOk = WaitMp3Dma(&profile, &freeHalf);
        if (!waitOk) {
            printf("mp3 i2s dma wait failed\n");
            break;
        }

        filledFrames = FillMp3PcmHalf(&playback,
                                      g_mp3PcmBuffer[freeHalf]);
        if (filledFrames < 0) {
            break;
        }

        if (filledFrames < MP3_DMA_FRAMES_PER_HALF) {
            if (filledFrames > 0) {
                waitOk = WaitMp3Dma(&profile, &freeHalf);
                if (waitOk) {
                    memset(g_mp3PcmBuffer[freeHalf], 0,
                           sizeof(g_mp3PcmBuffer[freeHalf]));
                    I2sPrepareDmaBuffer(g_mp3PcmBuffer[freeHalf],
                                        MP3_DMA_HALF_SAMPLE_CAPACITY);
                    waitOk = WaitMp3Dma(&profile, &freeHalf);
                }
            } else {
                waitOk = WaitMp3Dma(&profile, &freeHalf);
            }
            if (!waitOk) {
                printf("mp3 i2s dma drain failed\n");
            }
            playbackCompleted = waitOk && !g_mp3StopRequested;
            break;
        }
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

static bool WaitMp3Dma(Mp3Profile_t *profile, uint32_t *freeHalf)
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
    waitOk = I2sWaitDma(MP3_DMA_WAIT_TIMEOUT, freeHalf);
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
