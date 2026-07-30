#include "record_audio.h"

#include <string.h>

#include "FreeRTOS.h"
#include "cmsis_os2.h"
#include "drv_mic.h"
#include "ff.h"
#include "user_assert.h"
#include "user_fs.h"
#include "user_memory.h"
#include "user_utils.h"

#define RECORD_AUDIO_BUFFER_SAMPLES     16384
#define RECORD_AUDIO_TIMEOUT_MS         1000
#define RECORD_AUDIO_WAV_HEADER_SIZE    44
#define RECORD_AUDIO_PATH_LENGTH        (FF_LFN_BUF + 10)
#define RECORD_AUDIO_WRITE_BLOCK_SIZE   ((RECORD_AUDIO_BUFFER_SAMPLES / 2) * sizeof(int16_t))
#define RECORD_AUDIO_WRITE_BLOCK_COUNT  128
#define RECORD_AUDIO_WRITE_QUEUE_LENGTH (RECORD_AUDIO_WRITE_BLOCK_COUNT + 1)
#define RECORD_AUDIO_WRITER_STACK_SIZE  (8 * 1024)
#define RECORD_AUDIO_GAIN               16

typedef struct {
    uint32_t blockIndex;
    uint32_t dataSize;
} RecordAudioWriteMessage_t;

__attribute__((section(".axi_ram"), aligned(32)))
static int16_t g_recordAudioBuffer[RECORD_AUDIO_BUFFER_SAMPLES];

static FIL *g_recordAudioFile;
static RecordAudioError_t g_recordAudioLastError;
static uint32_t g_recordAudioSampleRate;
static volatile uint32_t g_recordAudioWrittenSamples;
static uint32_t g_recordAudioQueuedSamples;
static uint32_t g_recordAudioMaxDataSize;
static bool g_recordAudioInternalStorage;
static bool g_recordAudioStreaming;
static char g_recordAudioPath[RECORD_AUDIO_PATH_LENGTH];
static osThreadId_t g_recordAudioWriterTaskId;
static osMessageQueueId_t g_recordAudioWriteQueue;
static osSemaphoreId_t g_recordAudioFreeBlockSemaphore;
static osSemaphoreId_t g_recordAudioWriterStoppedSemaphore;
static volatile bool g_recordAudioWriterError;
static volatile bool g_recordAudioWriterDiscard;
static bool g_recordAudioWriterActive;
static uint32_t g_recordAudioWriteBlockIndex;
static uint8_t *g_recordAudioWriteBuffer;
static StaticTask_t g_recordAudioWriterTaskControlBlock;
static uint8_t g_recordAudioWriterTaskStack[RECORD_AUDIO_WRITER_STACK_SIZE] __attribute__((section(".axi_ram.record_writer_stack"), aligned(32)));

static void RecordAudioWriterTask(void *argument);
static bool StartRecordWriter(void);
static void StopRecordWriter(bool keepData);
static void WriteLe16(uint8_t *data, uint16_t value);
static void WriteLe32(uint8_t *data, uint32_t value);
static void BuildWavHeader(uint8_t *header, uint32_t sampleRate, uint32_t dataSize);
static bool WriteFileData(FIL *file, const void *data, uint32_t size);
static void CopyAmplifiedSamples(int16_t *destination, const int16_t *source, uint32_t sampleCount);
static bool RecordAudioStorageAccessBegin(void);
static void RecordAudioStorageAccessEnd(void);
static void CloseRecordFile(void);

void RecordAudioInit(void)
{
    const osThreadAttr_t writerTaskAttributes = {
        .name = "RecordWriter",
        .cb_mem = &g_recordAudioWriterTaskControlBlock,
        .cb_size = sizeof(g_recordAudioWriterTaskControlBlock),
        .stack_mem = g_recordAudioWriterTaskStack,
        .stack_size = sizeof(g_recordAudioWriterTaskStack),
        .priority = osPriorityNormal,
    };

    g_recordAudioWriteQueue = osMessageQueueNew(RECORD_AUDIO_WRITE_QUEUE_LENGTH, sizeof(RecordAudioWriteMessage_t), NULL);
    ASSERT(g_recordAudioWriteQueue != NULL);
    g_recordAudioFreeBlockSemaphore = osSemaphoreNew(RECORD_AUDIO_WRITE_BLOCK_COUNT, RECORD_AUDIO_WRITE_BLOCK_COUNT, NULL);
    ASSERT(g_recordAudioFreeBlockSemaphore != NULL);
    g_recordAudioWriterStoppedSemaphore = osSemaphoreNew(1, 0, NULL);
    ASSERT(g_recordAudioWriterStoppedSemaphore != NULL);
    g_recordAudioWriterTaskId = osThreadNew(RecordAudioWriterTask, NULL, &writerTaskAttributes);
    ASSERT(g_recordAudioWriterTaskId != NULL);
}

bool RecordAudio(uint32_t durationMs, const char *filePath)
{
    RecordAudioProcessResult_t processResult;
    uint64_t requestedSamples;
    uint32_t sampleRate;
    uint32_t maxDataSize;
    bool started;
    bool stopped;

    if (durationMs == 0) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_ARGUMENT;
        return false;
    }
    sampleRate = MicGetSampleRate();
    requestedSamples = ((uint64_t)sampleRate * durationMs) / 1000;
    if ((requestedSamples == 0) || (requestedSamples > ((UINT32_MAX - 36) / sizeof(int16_t)))) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_ARGUMENT;
        return false;
    }
    maxDataSize = (uint32_t)requestedSamples * sizeof(int16_t);
    started = RecordAudioStart(filePath, maxDataSize);
    if (!started) {
        return false;
    }

    do {
        processResult = RecordAudioProcess();
    } while (processResult == RECORD_AUDIO_PROCESS_CONTINUE);

    stopped = RecordAudioStop(processResult == RECORD_AUDIO_PROCESS_COMPLETE);
    return (processResult == RECORD_AUDIO_PROCESS_COMPLETE) && stopped;
}

bool RecordAudioStart(const char *filePath, uint32_t maxDataSize)
{
    FRESULT fileResult;
    uint8_t wavHeader[RECORD_AUDIO_WAV_HEADER_SIZE];
    size_t pathLength;
    int internalPathCompare;
    int sdPathCompare;
    bool accessReady;
    bool storageReady;
    bool writeOk;
    bool writerStarted;
    bool captureOk;

    g_recordAudioLastError = RECORD_AUDIO_ERROR_NONE;
    if ((g_recordAudioFile != NULL) || (filePath == NULL) || (filePath[0] == '\0') || (maxDataSize < sizeof(int16_t))) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_ARGUMENT;
        return false;
    }
    pathLength = strlen(filePath);
    if (pathLength >= sizeof(g_recordAudioPath)) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_ARGUMENT;
        return false;
    }
    internalPathCompare = strncmp(filePath, "0:", 2);
    sdPathCompare = strncmp(filePath, "1:", 2);
    if ((internalPathCompare != 0) && (sdPathCompare != 0)) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_ARGUMENT;
        return false;
    }

    g_recordAudioInternalStorage = internalPathCompare == 0;
    if (g_recordAudioInternalStorage) {
        storageReady = FsMcuStorageReady();
    } else {
        storageReady = FsSdIsMounted();
    }
    if (!storageReady) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_STORAGE;
        return false;
    }

    g_recordAudioFile = SRAM_MALLOC(sizeof(FIL));
    accessReady = RecordAudioStorageAccessBegin();
    if (!accessReady) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_STORAGE;
        CloseRecordFile();
        return false;
    }
    fileResult = f_open(g_recordAudioFile, filePath, FA_CREATE_ALWAYS | FA_WRITE);
    if (fileResult != FR_OK) {
        RecordAudioStorageAccessEnd();
        g_recordAudioLastError = RECORD_AUDIO_ERROR_OPEN;
        CloseRecordFile();
        return false;
    }

    g_recordAudioSampleRate = MicGetSampleRate();
    g_recordAudioWrittenSamples = 0;
    g_recordAudioQueuedSamples = 0;
    g_recordAudioMaxDataSize = maxDataSize & ~(uint32_t)(sizeof(int16_t) - 1);
    memcpy(g_recordAudioPath, filePath, pathLength + 1);
    BuildWavHeader(wavHeader, g_recordAudioSampleRate, 0);
    writeOk = WriteFileData(g_recordAudioFile, wavHeader, sizeof(wavHeader));
    RecordAudioStorageAccessEnd();
    if (!writeOk) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
        RecordAudioStop(false);
        return false;
    }

    writerStarted = StartRecordWriter();
    if (!writerStarted) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_STORAGE;
        RecordAudioStop(false);
        return false;
    }
    captureOk = MicStartStream(g_recordAudioBuffer, RECORD_AUDIO_BUFFER_SAMPLES);
    if (!captureOk) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_CAPTURE;
        RecordAudioStop(false);
        return false;
    }
    g_recordAudioStreaming = true;
    return true;
}

RecordAudioProcessResult_t RecordAudioProcess(void)
{
    uint32_t sampleOffset;
    uint32_t readySamples;
    uint32_t writeSamples;
    uint32_t remainingDataSize;
    RecordAudioWriteMessage_t writeMessage;
    osStatus_t semaphoreStatus;
    osStatus_t queueStatus;
    bool captureOk;

    if ((g_recordAudioFile == NULL) || !g_recordAudioStreaming) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_ARGUMENT;
        return RECORD_AUDIO_PROCESS_ERROR;
    }
    if (g_recordAudioWriterError) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
        return RECORD_AUDIO_PROCESS_ERROR;
    }
    captureOk = MicWaitStream(RECORD_AUDIO_TIMEOUT_MS, &sampleOffset, &readySamples);
    if (!captureOk) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_CAPTURE;
        return RECORD_AUDIO_PROCESS_ERROR;
    }

    remainingDataSize = g_recordAudioMaxDataSize - g_recordAudioQueuedSamples * sizeof(int16_t);
    writeSamples = remainingDataSize / sizeof(int16_t);
    if (writeSamples > readySamples) {
        writeSamples = readySamples;
    }
    semaphoreStatus = osSemaphoreAcquire(g_recordAudioFreeBlockSemaphore, 0);
    if (semaphoreStatus != osOK) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
        return RECORD_AUDIO_PROCESS_ERROR;
    }

    writeMessage.blockIndex = g_recordAudioWriteBlockIndex;
    writeMessage.dataSize = writeSamples * sizeof(int16_t);
    CopyAmplifiedSamples((int16_t *)&g_recordAudioWriteBuffer[writeMessage.blockIndex * RECORD_AUDIO_WRITE_BLOCK_SIZE], &g_recordAudioBuffer[sampleOffset], writeSamples);
    queueStatus = osMessageQueuePut(g_recordAudioWriteQueue, &writeMessage, 0, 0);
    if (queueStatus != osOK) {
        osSemaphoreRelease(g_recordAudioFreeBlockSemaphore);
        g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
        return RECORD_AUDIO_PROCESS_ERROR;
    }
    g_recordAudioWriteBlockIndex++;
    if (g_recordAudioWriteBlockIndex >= RECORD_AUDIO_WRITE_BLOCK_COUNT) {
        g_recordAudioWriteBlockIndex = 0;
    }
    g_recordAudioQueuedSamples += writeSamples;
    if (g_recordAudioQueuedSamples * sizeof(int16_t) >= g_recordAudioMaxDataSize) {
        return RECORD_AUDIO_PROCESS_COMPLETE;
    }
    return RECORD_AUDIO_PROCESS_CONTINUE;
}

bool RecordAudioPause(void)
{
    bool stopOk;

    if ((g_recordAudioFile == NULL) || !g_recordAudioStreaming) {
        return false;
    }
    stopOk = MicStopStream();
    if (!stopOk) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_CAPTURE;
        return false;
    }
    g_recordAudioStreaming = false;
    return true;
}

bool RecordAudioResume(void)
{
    bool captureOk;

    if ((g_recordAudioFile == NULL) || g_recordAudioStreaming) {
        return false;
    }
    captureOk = MicStartStream(g_recordAudioBuffer, RECORD_AUDIO_BUFFER_SAMPLES);
    if (!captureOk) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_CAPTURE;
        return false;
    }
    g_recordAudioStreaming = true;
    return true;
}

bool RecordAudioStop(bool keepFile)
{
    FRESULT fileResult;
    uint8_t wavHeader[RECORD_AUDIO_WAV_HEADER_SIZE];
    uint32_t dataSize;
    bool accessReady;
    bool stopOk = true;
    bool writeOk;
    bool saveFile;

    if (g_recordAudioFile == NULL) {
        return false;
    }
    if (g_recordAudioStreaming) {
        stopOk = MicStopStream();
        g_recordAudioStreaming = false;
        if (!stopOk && (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE)) {
            g_recordAudioLastError = RECORD_AUDIO_ERROR_CAPTURE;
        }
    }

    saveFile = keepFile && (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE);
    StopRecordWriter(saveFile);
    if (g_recordAudioWriterError && (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE)) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
    }
    if (g_recordAudioLastError != RECORD_AUDIO_ERROR_NONE) {
        saveFile = false;
    }

    accessReady = RecordAudioStorageAccessBegin();
    if (!accessReady) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_STORAGE;
        CloseRecordFile();
        return false;
    }
    if (saveFile) {
        dataSize = g_recordAudioWrittenSamples * sizeof(int16_t);
        BuildWavHeader(wavHeader, g_recordAudioSampleRate, dataSize);
        fileResult = f_lseek(g_recordAudioFile, 0);
        if (fileResult == FR_OK) {
            writeOk = WriteFileData(g_recordAudioFile, wavHeader, sizeof(wavHeader));
            if (!writeOk && (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE)) {
                g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
            }
        } else if (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE) {
            g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
        }
    }

    fileResult = f_close(g_recordAudioFile);
    if ((fileResult != FR_OK) && (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE)) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_CLOSE;
    }
    if (!saveFile) {
        fileResult = f_unlink(g_recordAudioPath);
        if ((fileResult != FR_OK) && (fileResult != FR_NO_FILE) && (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE)) {
            g_recordAudioLastError = RECORD_AUDIO_ERROR_CLOSE;
        }
    }
    RecordAudioStorageAccessEnd();
    CloseRecordFile();
    return stopOk && (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE);
}

RecordAudioError_t RecordAudioGetLastError(void)
{
    return g_recordAudioLastError;
}

static void RecordAudioWriterTask(void *argument)
{
    RecordAudioWriteMessage_t writeMessage;
    osStatus_t queueStatus;
    osStatus_t releaseStatus;
    uint8_t *writeData;
    bool accessReady;
    bool writeOk;

    UNUSED(argument);
    while (1) {
        queueStatus = osMessageQueueGet(g_recordAudioWriteQueue, &writeMessage, NULL, osWaitForever);
        ASSERT(queueStatus == osOK);
        if (writeMessage.dataSize == 0) {
            releaseStatus = osSemaphoreRelease(g_recordAudioWriterStoppedSemaphore);
            ASSERT(releaseStatus == osOK);
            continue;
        }

        if (!g_recordAudioWriterDiscard && !g_recordAudioWriterError) {
            accessReady = RecordAudioStorageAccessBegin();
            if (accessReady) {
                writeData = &g_recordAudioWriteBuffer[writeMessage.blockIndex * RECORD_AUDIO_WRITE_BLOCK_SIZE];
                writeOk = WriteFileData(g_recordAudioFile, writeData, writeMessage.dataSize);
                RecordAudioStorageAccessEnd();
                if (writeOk) {
                    g_recordAudioWrittenSamples += writeMessage.dataSize / sizeof(int16_t);
                } else {
                    g_recordAudioWriterError = true;
                }
            } else {
                g_recordAudioWriterError = true;
            }
        }
        releaseStatus = osSemaphoreRelease(g_recordAudioFreeBlockSemaphore);
        ASSERT(releaseStatus == osOK);
    }
}

static bool StartRecordWriter(void)
{
    uint32_t queuedMessages;
    uint32_t freeBlocks;

    if (g_recordAudioWriterActive) {
        return false;
    }
    queuedMessages = osMessageQueueGetCount(g_recordAudioWriteQueue);
    freeBlocks = osSemaphoreGetCount(g_recordAudioFreeBlockSemaphore);
    if ((queuedMessages != 0) || (freeBlocks != RECORD_AUDIO_WRITE_BLOCK_COUNT)) {
        return false;
    }

    g_recordAudioWriteBuffer = ExtMalloc(RECORD_AUDIO_WRITE_BLOCK_SIZE * RECORD_AUDIO_WRITE_BLOCK_COUNT);
    if (g_recordAudioWriteBuffer == NULL) {
        return false;
    }
    g_recordAudioWriterError = false;
    g_recordAudioWriterDiscard = false;
    g_recordAudioWriteBlockIndex = 0;
    g_recordAudioWriterActive = true;
    return true;
}

static void StopRecordWriter(bool keepData)
{
    RecordAudioWriteMessage_t stopMessage = {0};
    osStatus_t queueStatus;
    osStatus_t waitStatus;

    if (!g_recordAudioWriterActive) {
        return;
    }
    g_recordAudioWriterDiscard = !keepData;
    queueStatus = osMessageQueuePut(g_recordAudioWriteQueue, &stopMessage, 0, osWaitForever);
    ASSERT(queueStatus == osOK);
    waitStatus = osSemaphoreAcquire(g_recordAudioWriterStoppedSemaphore, osWaitForever);
    ASSERT(waitStatus == osOK);
    ExtFree(g_recordAudioWriteBuffer);
    g_recordAudioWriteBuffer = NULL;
    g_recordAudioWriterActive = false;
}

static void WriteLe16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
}

static void WriteLe32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
    data[2] = (uint8_t)(value >> 16);
    data[3] = (uint8_t)(value >> 24);
}

static void BuildWavHeader(uint8_t *header, uint32_t sampleRate, uint32_t dataSize)
{
    memcpy(&header[0], "RIFF", 4);
    WriteLe32(&header[4], 36 + dataSize);
    memcpy(&header[8], "WAVE", 4);
    memcpy(&header[12], "fmt ", 4);
    WriteLe32(&header[16], 16);
    WriteLe16(&header[20], 1);
    WriteLe16(&header[22], 1);
    WriteLe32(&header[24], sampleRate);
    WriteLe32(&header[28], sampleRate * sizeof(int16_t));
    WriteLe16(&header[32], sizeof(int16_t));
    WriteLe16(&header[34], 16);
    memcpy(&header[36], "data", 4);
    WriteLe32(&header[40], dataSize);
}

static bool WriteFileData(FIL *file, const void *data, uint32_t size)
{
    FRESULT fileResult;
    UINT writtenBytes;

    fileResult = f_write(file, data, size, &writtenBytes);
    return (fileResult == FR_OK) && (writtenBytes == size);
}

static void CopyAmplifiedSamples(int16_t *destination, const int16_t *source, uint32_t sampleCount)
{
    uint32_t sampleIndex;

    for (sampleIndex = 0; sampleIndex < sampleCount; sampleIndex++) {
        int32_t amplifiedSample;

        amplifiedSample = (int32_t)source[sampleIndex] * RECORD_AUDIO_GAIN;
        if (amplifiedSample > 32767) {
            amplifiedSample = 32767;
        } else if (amplifiedSample < -32768) {
            amplifiedSample = -32768;
        }
        destination[sampleIndex] = (int16_t)amplifiedSample;
    }
}

static bool RecordAudioStorageAccessBegin(void)
{
    if (!g_recordAudioInternalStorage) {
        return true;
    }
    return FsMcuAccessBegin();
}

static void RecordAudioStorageAccessEnd(void)
{
    if (g_recordAudioInternalStorage) {
        FsMcuAccessEnd();
    }
}

static void CloseRecordFile(void)
{
    SRAM_FREE(g_recordAudioFile);
    g_recordAudioFile = NULL;
    g_recordAudioStreaming = false;
    g_recordAudioPath[0] = '\0';
}
