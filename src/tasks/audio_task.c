#include "audio_task.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "cmsis_os2.h"
#include "drv_flash.h"
#include "drv_i2s.h"
#include "ff.h"
#include "main.h"
#include "minimp3.h"
#include "play_music.h"
#include "record_audio.h"
#include "user_assert.h"
#include "user_fs.h"

#define AUDIO_TASK_STACK_SIZE      (32 * 1024)
#define AUDIO_EVENT_IDLE           0x01
#define MP3_INPUT_BUFFER_SIZE      8192
#define MP3_INPUT_REFILL_THRESHOLD 4096
#define MP3_HEADER_SIZE            4
#define MP3_DMA_FRAMES_PER_HALF    3
#define MP3_DMA_HALF_SAMPLE_CAPACITY \
    (MINIMP3_MAX_SAMPLES_PER_FRAME * MP3_DMA_FRAMES_PER_HALF)
#define MP3_DMA_WAIT_TIMEOUT       1000
#define MP3_PROFILE_REPORT_FRAMES  200
#define WAV_HEADER_SIZE            44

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
    const uint8_t *flashData;
    Mp3Profile_t *profile;
    uint32_t flashSize;
    uint32_t flashOffset;
    uint32_t validBytes;
    uint32_t audioFreq;
    uint16_t frameSampleCount;
    bool flashSource;
    bool endOfFile;
} Mp3Playback_t;

typedef enum {
    MP3_SOURCE_FILE,
    MP3_SOURCE_FLASH,
} Mp3SourceType_t;

typedef enum {
    AUDIO_COMMAND_PLAY_MP3,
    AUDIO_COMMAND_PLAY_WAV,
    AUDIO_COMMAND_RECORD_WAV,
} AudioCommandType_t;

typedef struct {
    uint32_t version;
    uint32_t elapsedSeconds;
    uint32_t elapsedDeciseconds;
    uint32_t fileOffset;
    uint32_t flashAddress;
    uint32_t flashSize;
    uint32_t maxRecordDataSize;
    Mp3SourceType_t sourceType;
    AudioCommandType_t commandType;
    char path[PLAY_MUSIC_PATH_LENGTH];
} AudioCommand_t;

static void AudioTask(void *argument);
static bool QueueAudioCommand(AudioCommand_t *command);
static void PlayMp3(const AudioCommand_t *command);
static void PlayWav(const AudioCommand_t *command);
static void RecordWav(const AudioCommand_t *command);
static int FillWavPcmHalf(FIL *file, uint32_t *remainingBytes, uint16_t channelCount, int16_t *pcmBuffer);
static bool ReadWavHeader(FIL *file, uint32_t *sampleRate, uint16_t *channelCount, uint32_t *dataSize);
static uint16_t ReadLe16(const uint8_t *data);
static uint32_t ReadLe32(const uint8_t *data);
static int FillMp3PcmHalf(Mp3Playback_t *playback,
                          mp3d_sample_t *pcmBuffer);
static int DecodeNextMp3Frame(Mp3Playback_t *playback,
                              mp3d_sample_t *pcmBuffer,
                              mp3dec_frame_info_t *frameInfo);
static bool FillMp3Input(Mp3Playback_t *playback);
static void ConsumeMp3Input(uint32_t *validBytes, uint32_t consumedBytes);
static uint16_t PrepareMp3Pcm(mp3d_sample_t *pcmBuffer, int sampleCount,
                              int channelCount);
static bool WaitMp3Dma(Mp3Profile_t *profile, uint32_t *freeHalf);
static bool WaitAudioDma(uint32_t timeout, uint32_t *freeHalf);
static void ResetMp3Profile(Mp3Profile_t *profile);
static void PrintMp3Profile(Mp3Profile_t *profile, uint32_t audioFreq);

static osThreadId_t g_audioTaskId;
static osMessageQueueId_t g_audioQueue;
static osEventFlagsId_t g_audioEventFlags;
static osMutexId_t g_audioControlMutex;
static uint32_t g_audioCommandVersion;
static volatile bool g_audioPauseRequested;
static volatile bool g_audioStopRequested;
static volatile bool g_recordKeepFile = true;
static volatile AudioTaskRecordState_t g_audioRecordState = AUDIO_TASK_RECORD_IDLE;
static bool g_audioDmaPaused;
static StaticTask_t g_audioTaskControlBlock;
static uint8_t g_audioTaskStack[AUDIO_TASK_STACK_SIZE]               __attribute__((section(".axi_ram.audio_stack"), aligned(32)));
static mp3dec_t g_mp3Decoder                                        __attribute__((section(".axi_ram.mp3_decoder"), aligned(32)));
static uint8_t g_mp3InputBuffer[MP3_INPUT_BUFFER_SIZE]              __attribute__((section(".axi_ram.mp3_input"), aligned(32)));
static mp3d_sample_t g_mp3PcmBuffer[2][MP3_DMA_HALF_SAMPLE_CAPACITY] __attribute__((section(".d2_ram.mp3_pcm"), aligned(32)));

void CreateAudioTask(void)
{
    const osThreadAttr_t audioTaskAttributes = {
        .name = "AudioTask",
        .cb_mem = &g_audioTaskControlBlock,
        .cb_size = sizeof(g_audioTaskControlBlock),
        .stack_mem = g_audioTaskStack,
        .stack_size = sizeof(g_audioTaskStack),
        .priority = osPriorityHigh1,
    };

    PlayMusicInit();
    RecordAudioInit();
    g_audioQueue = osMessageQueueNew(1, sizeof(AudioCommand_t), NULL);
    ASSERT(g_audioQueue != NULL);
    g_audioEventFlags = osEventFlagsNew(NULL);
    ASSERT(g_audioEventFlags != NULL);
    g_audioControlMutex = osMutexNew(NULL);
    ASSERT(g_audioControlMutex != NULL);
    osEventFlagsSet(g_audioEventFlags, AUDIO_EVENT_IDLE);

    g_audioTaskId = osThreadNew(AudioTask, NULL, &audioTaskAttributes);
    ASSERT(g_audioTaskId != NULL);
}

bool AudioTaskPlay(const char *path)
{
    return AudioTaskPlayFrom(path, 0, 0);
}

bool AudioTaskPlayFrom(const char *path, uint32_t elapsedSeconds, uint32_t fileOffset)
{
    AudioCommand_t command;
    size_t pathLength;

    if (path == NULL) {
        return false;
    }

    pathLength = strlen(path);
    if (pathLength >= sizeof(command.path)) {
        return false;
    }

    memset(&command, 0, sizeof(command));
    command.commandType = AUDIO_COMMAND_PLAY_MP3;
    command.sourceType = MP3_SOURCE_FILE;
    command.elapsedSeconds = elapsedSeconds;
    command.fileOffset = fileOffset;
    memcpy(command.path, path, pathLength + 1);
    return QueueAudioCommand(&command);
}

bool AudioTaskPlayFlash(uint32_t flashAddress, uint32_t size)
{
    AudioCommand_t command;
    uint32_t flashOffset;

    if ((flashAddress < FLASH_BASE_ADDRESS) || (size == 0)) {
        return false;
    }
    flashOffset = flashAddress - FLASH_BASE_ADDRESS;
    if ((flashOffset > FLASH_SIZE_BYTES) ||
            (size > FLASH_SIZE_BYTES - flashOffset)) {
        return false;
    }

    memset(&command, 0, sizeof(command));
    command.commandType = AUDIO_COMMAND_PLAY_MP3;
    command.sourceType = MP3_SOURCE_FLASH;
    command.flashAddress = flashAddress;
    command.flashSize = size;
    return QueueAudioCommand(&command);
}

bool AudioTaskPlayWav(const char *path, uint32_t elapsedDeciseconds)
{
    AudioCommand_t command;
    size_t pathLength;

    if (path == NULL) {
        return false;
    }
    pathLength = strlen(path);
    if (pathLength >= sizeof(command.path)) {
        return false;
    }

    memset(&command, 0, sizeof(command));
    command.commandType = AUDIO_COMMAND_PLAY_WAV;
    command.elapsedDeciseconds = elapsedDeciseconds;
    memcpy(command.path, path, pathLength + 1);
    return QueueAudioCommand(&command);
}

bool AudioTaskRecord(const char *path, uint32_t maxDataSize)
{
    AudioCommand_t command;
    size_t pathLength;
    bool queued;

    if ((path == NULL) || (maxDataSize < sizeof(int16_t))) {
        return false;
    }
    pathLength = strlen(path);
    if (pathLength >= sizeof(command.path)) {
        return false;
    }

    memset(&command, 0, sizeof(command));
    command.commandType = AUDIO_COMMAND_RECORD_WAV;
    command.maxRecordDataSize = maxDataSize;
    memcpy(command.path, path, pathLength + 1);
    g_recordKeepFile = true;
    g_audioRecordState = AUDIO_TASK_RECORD_QUEUED;
    queued = QueueAudioCommand(&command);
    if (!queued) {
        g_audioRecordState = AUDIO_TASK_RECORD_ERROR;
    }
    return queued;
}

static bool QueueAudioCommand(AudioCommand_t *command)
{
    osStatus_t status;

    status = osMutexAcquire(g_audioControlMutex, osWaitForever);
    if (status != osOK) {
        return false;
    }
    g_audioCommandVersion++;
    g_audioStopRequested = true;
    g_audioPauseRequested = false;
    osMessageQueueReset(g_audioQueue);
    osEventFlagsClear(g_audioEventFlags, AUDIO_EVENT_IDLE);

    command->version = g_audioCommandVersion;
    status = osMessageQueuePut(g_audioQueue, command, 0, 0);
    if (status != osOK) {
        osEventFlagsSet(g_audioEventFlags, AUDIO_EVENT_IDLE);
    }
    osMutexRelease(g_audioControlMutex);
    return status == osOK;
}

void AudioTaskPause(void)
{
    g_audioPauseRequested = true;
}

void AudioTaskResume(void)
{
    g_audioPauseRequested = false;
}

void AudioTaskStop(void)
{
    osStatus_t status;

    status = osMutexAcquire(g_audioControlMutex, osWaitForever);
    if (status != osOK) {
        return;
    }

    g_audioCommandVersion++;
    g_audioStopRequested = true;
    g_audioPauseRequested = false;
    osMutexRelease(g_audioControlMutex);
}

void AudioTaskRecordStop(bool keepFile)
{
    g_recordKeepFile = keepFile;
    AudioTaskStop();
}

bool AudioTaskStopAndWait(uint32_t timeout)
{
    uint32_t flags;

    AudioTaskStop();
    flags = osEventFlagsWait(g_audioEventFlags, AUDIO_EVENT_IDLE,
                             osFlagsWaitAny | osFlagsNoClear, timeout);
    return (flags & osFlagsError) == 0;
}

AudioTaskRecordState_t AudioTaskGetRecordState(void)
{
    return g_audioRecordState;
}

static void AudioTask(void *argument)
{
    AudioCommand_t command;
    osStatus_t status;
    uint32_t queuedCommands;
    bool commandCurrent;

    (void)argument;

    for (;;) {
        status = osMessageQueueGet(g_audioQueue, &command, NULL,
                                   osWaitForever);
        if (status != osOK) {
            continue;
        }

        osEventFlagsClear(g_audioEventFlags, AUDIO_EVENT_IDLE);
        status = osMutexAcquire(g_audioControlMutex, osWaitForever);
        if (status != osOK) {
            osEventFlagsSet(g_audioEventFlags, AUDIO_EVENT_IDLE);
            continue;
        }

        g_audioStopRequested = false;
        g_audioPauseRequested = false;
        g_audioDmaPaused = false;
        commandCurrent = command.version == g_audioCommandVersion;
        osMutexRelease(g_audioControlMutex);

        if (commandCurrent) {
            if (command.commandType == AUDIO_COMMAND_RECORD_WAV) {
                RecordWav(&command);
            } else if (command.commandType == AUDIO_COMMAND_PLAY_WAV) {
                PlayWav(&command);
            } else {
                PlayMp3(&command);
            }
        }

        status = osMutexAcquire(g_audioControlMutex, osWaitForever);
        if (status == osOK) {
            queuedCommands = osMessageQueueGetCount(g_audioQueue);
            if (queuedCommands == 0) {
                osEventFlagsSet(g_audioEventFlags, AUDIO_EVENT_IDLE);
            }
            osMutexRelease(g_audioControlMutex);
        }
    }
}

static void RecordWav(const AudioCommand_t *command)
{
    RecordAudioProcessResult_t processResult;
    bool started;
    bool paused;
    bool operationOk;
    bool keepFile;

    started = RecordAudioStart(command->path, command->maxRecordDataSize);
    if (!started) {
        g_audioRecordState = AUDIO_TASK_RECORD_ERROR;
        printf("audio record start failed, error=%u\n", (unsigned int)RecordAudioGetLastError());
        return;
    }
    g_audioRecordState = AUDIO_TASK_RECORDING;
    paused = false;
    keepFile = true;
    processResult = RECORD_AUDIO_PROCESS_CONTINUE;

    while (!g_audioStopRequested) {
        if (g_audioPauseRequested && !paused) {
            operationOk = RecordAudioPause();
            if (!operationOk) {
                processResult = RECORD_AUDIO_PROCESS_ERROR;
                break;
            }
            paused = true;
            g_audioRecordState = AUDIO_TASK_RECORD_PAUSED;
        } else if (!g_audioPauseRequested && paused) {
            operationOk = RecordAudioResume();
            if (!operationOk) {
                processResult = RECORD_AUDIO_PROCESS_ERROR;
                break;
            }
            paused = false;
            g_audioRecordState = AUDIO_TASK_RECORDING;
        }

        if (paused) {
            osDelay(20);
            continue;
        }
        processResult = RecordAudioProcess();
        if (processResult != RECORD_AUDIO_PROCESS_CONTINUE) {
            break;
        }
    }

    if (g_audioStopRequested) {
        keepFile = g_recordKeepFile;
    } else if (processResult == RECORD_AUDIO_PROCESS_ERROR) {
        keepFile = false;
    }
    operationOk = RecordAudioStop(keepFile);
    if (!operationOk || (processResult == RECORD_AUDIO_PROCESS_ERROR)) {
        g_audioRecordState = AUDIO_TASK_RECORD_ERROR;
        printf("audio record stopped with error=%u\n", (unsigned int)RecordAudioGetLastError());
    } else if (!keepFile) {
        g_audioRecordState = AUDIO_TASK_RECORD_CANCELED;
    } else if (processResult == RECORD_AUDIO_PROCESS_COMPLETE) {
        g_audioRecordState = AUDIO_TASK_RECORD_SPACE_LIMIT;
    } else {
        g_audioRecordState = AUDIO_TASK_RECORD_COMPLETED;
    }
}

static void PlayWav(const AudioCommand_t *command)
{
    FIL file;
    FRESULT fileResult;
    uint32_t sampleRate;
    uint32_t dataSize;
    uint32_t remainingBytes;
    uint32_t startFrame;
    uint32_t startOffset;
    uint32_t freeHalf;
    uint16_t channelCount;
    uint16_t dmaSampleCount;
    int halfFrames[2];
    bool halfHasAudio[2];
    bool headerReady;
    bool audioReady;
    bool dmaReady;
    bool waitOk;
    bool stopOk;
    bool fileOpen;
    bool accessReady;
    uint32_t activeHalves;

    fileOpen = false;
    accessReady = FsMcuAccessBegin();
    if (!accessReady) {
        printf("wav storage access failed\n");
        return;
    }
    fileResult = f_open(&file, command->path, FA_READ);
    if (fileResult != FR_OK) {
        FsMcuAccessEnd();
        printf("wav open failed, path=%s, error=%u\n", command->path, (unsigned int)fileResult);
        return;
    }
    fileOpen = true;
    headerReady = ReadWavHeader(&file, &sampleRate, &channelCount, &dataSize);
    if (!headerReady) {
        FsMcuAccessEnd();
        printf("wav format invalid, path=%s\n", command->path);
        goto playback_end;
    }

    startFrame = (uint32_t)(((uint64_t)command->elapsedDeciseconds * sampleRate) / 10);
    startOffset = startFrame * channelCount * sizeof(int16_t);
    if (startOffset > dataSize) {
        startOffset = dataSize;
    }
    fileResult = f_lseek(&file, WAV_HEADER_SIZE + startOffset);
    FsMcuAccessEnd();
    if (fileResult != FR_OK) {
        printf("wav seek failed, error=%u\n", (unsigned int)fileResult);
        goto playback_end;
    }
    remainingBytes = dataSize - startOffset;
    if (remainingBytes == 0) {
        goto playback_end;
    }

    audioReady = I2sSetAudioFreq(sampleRate);
    if (!audioReady) {
        printf("wav i2s config failed, hz=%lu\n", (unsigned long)sampleRate);
        goto playback_end;
    }

    halfFrames[0] = FillWavPcmHalf(&file, &remainingBytes, channelCount, g_mp3PcmBuffer[0]);
    if (halfFrames[0] <= 0) {
        goto playback_end;
    }
    halfFrames[1] = FillWavPcmHalf(&file, &remainingBytes, channelCount, g_mp3PcmBuffer[1]);
    if (halfFrames[1] < 0) {
        goto playback_end;
    }
    halfHasAudio[0] = true;
    halfHasAudio[1] = halfFrames[1] > 0;
    activeHalves = halfHasAudio[1] ? 2 : 1;

    dmaSampleCount = MP3_DMA_HALF_SAMPLE_CAPACITY * 2;
    dmaReady = I2sStartDma(g_mp3PcmBuffer[0], dmaSampleCount);
    if (!dmaReady) {
        printf("wav i2s dma start failed\n");
        goto playback_end;
    }
    printf("wav play started, path=%s\n", command->path);

    while (activeHalves > 0) {
        waitOk = WaitAudioDma(MP3_DMA_WAIT_TIMEOUT, &freeHalf);
        if (!waitOk) {
            if (!g_audioStopRequested) {
                printf("wav i2s dma wait failed\n");
            }
            break;
        }
        if (halfHasAudio[freeHalf]) {
            halfHasAudio[freeHalf] = false;
            activeHalves--;
        }
        halfFrames[freeHalf] = FillWavPcmHalf(&file, &remainingBytes, channelCount, g_mp3PcmBuffer[freeHalf]);
        if (halfFrames[freeHalf] < 0) {
            break;
        }
        if (halfFrames[freeHalf] > 0) {
            halfHasAudio[freeHalf] = true;
            activeHalves++;
        }
    }

    stopOk = I2sStopDma();
    if (!stopOk) {
        printf("wav i2s dma stop failed\n");
    }
    printf("wav play stopped, path=%s\n", command->path);

playback_end:
    if (fileOpen) {
        accessReady = FsMcuAccessBegin();
        if (accessReady) {
            fileResult = f_close(&file);
            FsMcuAccessEnd();
            if (fileResult != FR_OK) {
                printf("wav close failed, error=%u\n", (unsigned int)fileResult);
            }
        } else {
            printf("wav storage close access failed\n");
        }
    }
}

static int FillWavPcmHalf(FIL *file, uint32_t *remainingBytes, uint16_t channelCount, int16_t *pcmBuffer)
{
    FRESULT fileResult;
    UINT readBytes;
    uint32_t frameCapacity;
    uint32_t frameCount;
    uint32_t readSize;
    uint32_t sampleIndex;
    uint32_t outputSampleCount;
    uint8_t volume;
    bool accessReady;

    memset(pcmBuffer, 0, MP3_DMA_HALF_SAMPLE_CAPACITY * sizeof(*pcmBuffer));
    if (*remainingBytes == 0) {
        I2sPrepareDmaBuffer(pcmBuffer, MP3_DMA_HALF_SAMPLE_CAPACITY);
        return 0;
    }

    frameCapacity = MP3_DMA_HALF_SAMPLE_CAPACITY / 2;
    readSize = frameCapacity * channelCount * sizeof(int16_t);
    if (readSize > *remainingBytes) {
        readSize = *remainingBytes;
    }
    accessReady = FsMcuAccessBegin();
    if (!accessReady) {
        printf("wav storage read access failed\n");
        return -1;
    }
    fileResult = f_read(file, g_mp3InputBuffer, readSize, &readBytes);
    FsMcuAccessEnd();
    if (fileResult != FR_OK) {
        printf("wav read failed, error=%u\n", (unsigned int)fileResult);
        return -1;
    }
    if ((readBytes == 0) || ((readBytes % (channelCount * sizeof(int16_t))) != 0)) {
        printf("wav data truncated\n");
        return -1;
    }
    *remainingBytes -= readBytes;
    frameCount = readBytes / (channelCount * sizeof(int16_t));
    outputSampleCount = frameCount * 2;
    if (channelCount == 1) {
        const int16_t *inputSamples;

        inputSamples = (const int16_t *)g_mp3InputBuffer;
        for (sampleIndex = 0; sampleIndex < frameCount; sampleIndex++) {
            pcmBuffer[sampleIndex * 2] = inputSamples[sampleIndex];
            pcmBuffer[sampleIndex * 2 + 1] = inputSamples[sampleIndex];
        }
    } else {
        memcpy(pcmBuffer, g_mp3InputBuffer, outputSampleCount * sizeof(*pcmBuffer));
    }

    volume = PlayMusicGetVolume();
    if (volume < 100) {
        for (sampleIndex = 0; sampleIndex < outputSampleCount; sampleIndex++) {
            int32_t scaledSample;

            scaledSample = (int32_t)pcmBuffer[sampleIndex] * volume / 100;
            pcmBuffer[sampleIndex] = (int16_t)scaledSample;
        }
    }
    I2sPrepareDmaBuffer(pcmBuffer, MP3_DMA_HALF_SAMPLE_CAPACITY);
    return (int)frameCount;
}

static bool ReadWavHeader(FIL *file, uint32_t *sampleRate, uint16_t *channelCount, uint32_t *dataSize)
{
    uint8_t header[WAV_HEADER_SIZE];
    FRESULT fileResult;
    UINT readBytes;
    FSIZE_t fileSize;
    uint16_t audioFormat;
    uint16_t bitsPerSample;
    uint16_t blockAlign;
    uint32_t byteRate;
    int riffCompare;
    int waveCompare;
    int formatCompare;
    int dataCompare;

    fileResult = f_read(file, header, sizeof(header), &readBytes);
    if ((fileResult != FR_OK) || (readBytes != sizeof(header))) {
        return false;
    }
    fileSize = f_size(file);
    riffCompare = memcmp(&header[0], "RIFF", 4);
    waveCompare = memcmp(&header[8], "WAVE", 4);
    formatCompare = memcmp(&header[12], "fmt ", 4);
    dataCompare = memcmp(&header[36], "data", 4);
    audioFormat = ReadLe16(&header[20]);
    *channelCount = ReadLe16(&header[22]);
    *sampleRate = ReadLe32(&header[24]);
    byteRate = ReadLe32(&header[28]);
    blockAlign = ReadLe16(&header[32]);
    bitsPerSample = ReadLe16(&header[34]);
    *dataSize = ReadLe32(&header[40]);
    return (riffCompare == 0) && (waveCompare == 0) && (formatCompare == 0) && (dataCompare == 0) &&
           (audioFormat == 1) && ((*channelCount == 1) || (*channelCount == 2)) && (*sampleRate > 0) &&
           (bitsPerSample == 16) && (blockAlign == *channelCount * sizeof(int16_t)) &&
           (byteRate == *sampleRate * blockAlign) && (*dataSize <= fileSize - WAV_HEADER_SIZE);
}

static uint16_t ReadLe16(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint32_t ReadLe32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static void PlayMp3(const AudioCommand_t *command)
{
    FIL file;
    FRESULT fileResult;
    Mp3Profile_t profile;
    Mp3Playback_t playback = {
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
    bool fileSource;
    bool fileOpen = false;
    bool playbackCompleted = false;

    fileSource = command->sourceType == MP3_SOURCE_FILE;
    if (fileSource) {
        fileResult = f_open(&file, command->path, FA_READ);
        if (fileResult != FR_OK) {
            printf("mp3 open failed, path=%s, error=%u\n", command->path, (unsigned int)fileResult);
            return;
        }
        fileOpen = true;
        playback.file = &file;

        if (command->fileOffset > 0) {
            fileResult = f_lseek(&file, command->fileOffset);
            if (fileResult != FR_OK) {
                printf("mp3 seek failed, error=%u\n", (unsigned int)fileResult);
                f_close(&file);
                return;
            }
        }
        PlayMusicPlaybackStarted(command->path, command->elapsedSeconds);
    } else {
        playback.flashSource = true;
        playback.flashData = (const uint8_t *)(uintptr_t)command->flashAddress;
        playback.flashSize = command->flashSize;
    }

    memset(&g_mp3Decoder, 0, sizeof(g_mp3Decoder));
    mp3dec_init(&g_mp3Decoder);
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    if (fileSource) {
        printf("mp3 play started, path=%s\n", command->path);
    } else {
        printf("mp3 play started, flash=0x%08lx, size=%lu\n", (unsigned long)command->flashAddress, (unsigned long)command->flashSize);
    }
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
        playbackCompleted = waitOk && !g_audioStopRequested;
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
            playbackCompleted = waitOk && !g_audioStopRequested;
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

    if (fileOpen) {
        fileResult = f_close(&file);
        if (fileResult != FR_OK) {
            printf("mp3 close failed, error=%u\n", (unsigned int)fileResult);
        }
    }
    if (fileSource) {
        printf("mp3 play stopped, path=%s\n", command->path);
        PlayMusicPlaybackStopped(command->path, playbackCompleted);
    } else {
        printf("mp3 play stopped, flash=0x%08lx\n", (unsigned long)command->flashAddress);
    }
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
            inputReady = FillMp3Input(playback);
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

static bool FillMp3Input(Mp3Playback_t *playback)
{
    FRESULT fileResult;
    UINT readBytes = 0;
    UINT readSize;
    uint32_t remainingBytes;

    if (playback->endOfFile ||
            (playback->validBytes == MP3_INPUT_BUFFER_SIZE)) {
        return true;
    }

    readSize = (UINT)(MP3_INPUT_BUFFER_SIZE - playback->validBytes);
    if (playback->flashSource) {
        remainingBytes = playback->flashSize - playback->flashOffset;
        if (readSize > remainingBytes) {
            readSize = (UINT)remainingBytes;
        }
        if (readSize > 0) {
            memcpy(g_mp3InputBuffer + playback->validBytes, playback->flashData + playback->flashOffset, readSize);
            playback->flashOffset += readSize;
            readBytes = readSize;
        }
    } else {
        fileResult = f_read(playback->file, g_mp3InputBuffer + playback->validBytes, readSize, &readBytes);
        if (fileResult != FR_OK) {
            printf("mp3 read failed, error=%u\n", (unsigned int)fileResult);
            return false;
        }
    }

    playback->validBytes += readBytes;
    if (playback->flashSource) {
        playback->endOfFile = playback->flashOffset >= playback->flashSize;
    } else {
        playback->endOfFile = readBytes < readSize;
    }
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

    startCycles = DWT->CYCCNT;
    waitOk = WaitAudioDma(MP3_DMA_WAIT_TIMEOUT, freeHalf);
    elapsedCycles = DWT->CYCCNT - startCycles;
    profile->waitCycles += elapsedCycles;
    return waitOk;
}

static bool WaitAudioDma(uint32_t timeout, uint32_t *freeHalf)
{
    bool waitOk;
    bool pauseOk;
    bool resumeOk;

    while (g_audioPauseRequested && !g_audioStopRequested) {
        if (!g_audioDmaPaused) {
            pauseOk = I2sPauseDma();
            if (!pauseOk) {
                return false;
            }
            g_audioDmaPaused = true;
        }
        osDelay(20);
    }
    if (g_audioStopRequested) {
        return false;
    }
    if (g_audioDmaPaused) {
        resumeOk = I2sResumeDma();
        if (!resumeOk) {
            return false;
        }
        g_audioDmaPaused = false;
    }
    waitOk = I2sWaitDma(timeout, freeHalf);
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
