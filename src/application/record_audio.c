#include "record_audio.h"

#include <string.h>

#include "drv_mic.h"
#include "ff.h"
#include "user_fs.h"
#include "user_memory.h"
#include "user_utils.h"

#define RECORD_AUDIO_BUFFER_SAMPLES 16384
#define RECORD_AUDIO_TIMEOUT_MS     1000
#define RECORD_AUDIO_WAV_HEADER_SIZE 44
#define RECORD_AUDIO_PATH_LENGTH    (FF_LFN_BUF + 10)

__attribute__((section(".axi_ram"), aligned(32)))
static int16_t g_recordAudioBuffer[RECORD_AUDIO_BUFFER_SAMPLES];

static FIL *g_recordAudioFile;
static RecordAudioError_t g_recordAudioLastError;
static uint32_t g_recordAudioSampleRate;
static uint32_t g_recordAudioWrittenSamples;
static uint32_t g_recordAudioMaxDataSize;
static bool g_recordAudioInternalStorage;
static bool g_recordAudioStreaming;
static char g_recordAudioPath[RECORD_AUDIO_PATH_LENGTH];

static void WriteLe16(uint8_t *data, uint16_t value);
static void WriteLe32(uint8_t *data, uint32_t value);
static void BuildWavHeader(uint8_t *header, uint32_t sampleRate, uint32_t dataSize);
static bool WriteFileData(FIL *file, const void *data, uint32_t size);
static bool RecordAudioStorageAccessBegin(void);
static void RecordAudioStorageAccessEnd(void);
static void CloseRecordFile(void);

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
    bool captureOk;
    bool accessReady;
    bool writeOk;

    if ((g_recordAudioFile == NULL) || !g_recordAudioStreaming) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_ARGUMENT;
        return RECORD_AUDIO_PROCESS_ERROR;
    }
    captureOk = MicWaitStream(RECORD_AUDIO_TIMEOUT_MS, &sampleOffset, &readySamples);
    if (!captureOk) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_CAPTURE;
        return RECORD_AUDIO_PROCESS_ERROR;
    }

    remainingDataSize = g_recordAudioMaxDataSize - g_recordAudioWrittenSamples * sizeof(int16_t);
    writeSamples = remainingDataSize / sizeof(int16_t);
    if (writeSamples > readySamples) {
        writeSamples = readySamples;
    }
    accessReady = RecordAudioStorageAccessBegin();
    if (!accessReady) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_STORAGE;
        return RECORD_AUDIO_PROCESS_ERROR;
    }
    writeOk = WriteFileData(g_recordAudioFile, &g_recordAudioBuffer[sampleOffset], writeSamples * sizeof(int16_t));
    RecordAudioStorageAccessEnd();
    if (!writeOk) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
        return RECORD_AUDIO_PROCESS_ERROR;
    }
    g_recordAudioWrittenSamples += writeSamples;
    if (g_recordAudioWrittenSamples * sizeof(int16_t) >= g_recordAudioMaxDataSize) {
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

    accessReady = RecordAudioStorageAccessBegin();
    if (!accessReady) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_STORAGE;
        CloseRecordFile();
        return false;
    }
    if (keepFile) {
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
    if (!keepFile) {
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
