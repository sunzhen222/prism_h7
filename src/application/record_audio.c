#include "record_audio.h"

#include <string.h>

#include "drv_mic.h"
#include "ff.h"
#include "user_fs.h"
#include "user_memory.h"

#define RECORD_AUDIO_BUFFER_SAMPLES 16384
#define RECORD_AUDIO_TIMEOUT_MS      1000
#define RECORD_AUDIO_WAV_HEADER_SIZE 44

__attribute__((section(".axi_ram"), aligned(32)))
static int16_t g_recordAudioBuffer[RECORD_AUDIO_BUFFER_SAMPLES];

static RecordAudioError_t g_recordAudioLastError;

static void WriteLe16(uint8_t *data, uint16_t value);
static void WriteLe32(uint8_t *data, uint32_t value);
static void BuildWavHeader(uint8_t *header, uint32_t sampleRate, uint32_t dataSize);
static bool WriteFileData(FIL *file, const void *data, uint32_t size);

bool RecordAudio(uint32_t durationMs, const char *filePath)
{
    FIL *file;
    FRESULT fileResult;
    uint8_t wavHeader[RECORD_AUDIO_WAV_HEADER_SIZE];
    uint64_t requestedSamples;
    uint32_t sampleRate;
    uint32_t totalSamples;
    uint32_t writtenSamples = 0;
    uint32_t sampleOffset;
    uint32_t readySamples;
    uint32_t writeSamples;
    uint32_t dataSize;
    int pathCompare;
    bool sdMounted;
    bool captureOk;
    bool writeOk;
    bool stopOk;

    g_recordAudioLastError = RECORD_AUDIO_ERROR_NONE;
    if ((durationMs == 0) || (filePath == NULL) || (filePath[0] == '\0')) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_ARGUMENT;
        return false;
    }
    pathCompare = strncmp(filePath, "1:", 2);
    if (pathCompare != 0) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_ARGUMENT;
        return false;
    }

    sdMounted = FsSdIsMounted();
    if (!sdMounted) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_STORAGE;
        return false;
    }

    sampleRate = MicGetSampleRate();
    requestedSamples = ((uint64_t)sampleRate * durationMs) / 1000;
    if ((requestedSamples == 0) || (requestedSamples > ((UINT32_MAX - 36) / sizeof(int16_t)))) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_ARGUMENT;
        return false;
    }
    totalSamples = (uint32_t)requestedSamples;

    file = SRAM_MALLOC(sizeof(FIL));
    fileResult = f_open(file, filePath, FA_CREATE_ALWAYS | FA_WRITE);
    if (fileResult != FR_OK) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_OPEN;
        SRAM_FREE(file);
        return false;
    }

    BuildWavHeader(wavHeader, sampleRate, 0);
    writeOk = WriteFileData(file, wavHeader, sizeof(wavHeader));
    if (!writeOk) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
        f_close(file);
        SRAM_FREE(file);
        return false;
    }

    captureOk = MicStartStream(g_recordAudioBuffer, RECORD_AUDIO_BUFFER_SAMPLES);
    if (!captureOk) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_CAPTURE;
        f_close(file);
        SRAM_FREE(file);
        return false;
    }
    while (writtenSamples < totalSamples) {
        captureOk = MicWaitStream(RECORD_AUDIO_TIMEOUT_MS, &sampleOffset, &readySamples);
        if (!captureOk) {
            g_recordAudioLastError = RECORD_AUDIO_ERROR_CAPTURE;
            break;
        }

        writeSamples = totalSamples - writtenSamples;
        if (writeSamples > readySamples) {
            writeSamples = readySamples;
        }
        writeOk = WriteFileData(file, &g_recordAudioBuffer[sampleOffset], writeSamples * sizeof(int16_t));
        if (!writeOk) {
            g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
            break;
        }
        writtenSamples += writeSamples;
    }

    stopOk = MicStopStream();
    if (!stopOk && (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE)) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_CAPTURE;
    }

    dataSize = writtenSamples * sizeof(int16_t);
    BuildWavHeader(wavHeader, sampleRate, dataSize);
    fileResult = f_lseek(file, 0);
    if (fileResult == FR_OK) {
        writeOk = WriteFileData(file, wavHeader, sizeof(wavHeader));
        if (!writeOk && (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE)) {
            g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
        }
    } else if (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_WRITE;
    }

    fileResult = f_close(file);
    if ((fileResult != FR_OK) && (g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE)) {
        g_recordAudioLastError = RECORD_AUDIO_ERROR_CLOSE;
    }
    SRAM_FREE(file);

    return g_recordAudioLastError == RECORD_AUDIO_ERROR_NONE;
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
