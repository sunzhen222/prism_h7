#include "mic_test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "drv_mic.h"
#include "ff.h"
#include "record_audio.h"
#include "test_cmd.h"
#include "user_memory.h"

#define MIC_TEST_SAMPLE_COUNT 1024
#define MIC_TEST_TIMEOUT_MS   1000
#define MIC_TEST_PRINT_COUNT  32

__attribute__((section(".d2_ram"), aligned(32)))
static int16_t g_micTestSamples[MIC_TEST_SAMPLE_COUNT];

static void MicTestFunc(int argc, char *argv[]);
static void RecordTestFunc(int argc, char *argv[]);
static void MicCaptureTest(void);
static uint32_t ReadLe32(const uint8_t *data);
static bool ReadRecordInfo(const char *filePath, uint32_t *fileSize, uint32_t *sampleRate, uint32_t *dataSize, int16_t *minSample, int16_t *maxSample);

void MicTestInit(void)
{
    RegisterTestCmd("mic", MicTestFunc);
    RegisterTestCmd("record:", RecordTestFunc);
}

static void RecordTestFunc(int argc, char *argv[])
{
    char *durationEnd;
    unsigned long durationSeconds;
    uint32_t durationMs;
    uint32_t fileSize;
    uint32_t wavSampleRate;
    uint32_t wavDataSize;
    int16_t minSample;
    int16_t maxSample;
    bool recordOk;
    bool infoOk;

    if (argc != 2) {
        printf("usage: #record: <seconds> <file path>\n");
        return;
    }

    durationSeconds = strtoul(argv[0], &durationEnd, 10);
    if ((durationEnd == argv[0]) || (*durationEnd != '\0') || (durationSeconds == 0) || (durationSeconds > (UINT32_MAX / 1000))) {
        printf("record invalid duration\n");
        return;
    }
    durationMs = (uint32_t)durationSeconds * 1000;

    printf("record start, duration=%lu seconds, path=%s\n", durationSeconds, argv[1]);
    recordOk = RecordAudio(durationMs, argv[1]);
    if (!recordOk) {
        printf("record failed, error=%lu, mic error=%lu\n", (unsigned long)RecordAudioGetLastError(), (unsigned long)MicGetLastError());
        return;
    }

    infoOk = ReadRecordInfo(argv[1], &fileSize, &wavSampleRate, &wavDataSize, &minSample, &maxSample);
    if (!infoOk) {
        printf("record completed but wav verification failed\n");
        return;
    }
    printf("record completed, file size=%lu bytes, sample rate=%lu hz, data size=%lu bytes, pcm min=%d, pcm max=%d\n", (unsigned long)fileSize, (unsigned long)wavSampleRate, (unsigned long)wavDataSize, minSample, maxSample);
}

static void MicTestFunc(int argc, char *argv[])
{
    (void)argv;

    if (argc != 0) {
        printf("usage: #mic\n");
        return;
    }

    MicCaptureTest();
}

static void MicCaptureTest(void)
{
    int64_t sampleSum = 0;
    int16_t minSample;
    int16_t maxSample;
    bool captureOk;

    captureOk = MicCapture(g_micTestSamples, MIC_TEST_SAMPLE_COUNT, MIC_TEST_TIMEOUT_MS);
    if (!captureOk) {
        printf("mic capture failed, error=%lu\n", (unsigned long)MicGetLastError());
        return;
    }

    minSample = g_micTestSamples[0];
    maxSample = g_micTestSamples[0];
    for (uint32_t i = 0; i < MIC_TEST_SAMPLE_COUNT; i++) {
        int16_t sample = g_micTestSamples[i];

        if (sample < minSample) {
            minSample = sample;
        }
        if (sample > maxSample) {
            maxSample = sample;
        }
        sampleSum += sample;
    }

    printf("mic clock=%lu hz, sample rate=%lu hz, samples=%u\n", (unsigned long)MicGetClockFreq(), (unsigned long)MicGetSampleRate(), MIC_TEST_SAMPLE_COUNT);
    printf("mic min=%d, max=%d, average=%ld, peak to peak=%ld\n", minSample, maxSample, (long)(sampleSum / MIC_TEST_SAMPLE_COUNT), (long)maxSample - minSample);
    printf("mic data:");
    for (uint32_t i = 0; i < MIC_TEST_PRINT_COUNT; i++) {
        printf(" %d", g_micTestSamples[i]);
    }
    printf("\n");
}

static uint32_t ReadLe32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static bool ReadRecordInfo(const char *filePath, uint32_t *fileSize, uint32_t *sampleRate, uint32_t *dataSize, int16_t *minSample, int16_t *maxSample)
{
    FIL *file;
    FRESULT fileResult;
    FRESULT pcmResult;
    UINT readBytes;
    UINT pcmBytes;
    uint8_t wavHeader[44];
    int riffCompare;
    int waveCompare;
    int dataCompare;
    bool infoOk;

    file = SRAM_MALLOC(sizeof(FIL));
    fileResult = f_open(file, filePath, FA_READ);
    if (fileResult != FR_OK) {
        SRAM_FREE(file);
        return false;
    }

    fileResult = f_read(file, wavHeader, sizeof(wavHeader), &readBytes);
    pcmResult = f_read(file, g_micTestSamples, sizeof(g_micTestSamples), &pcmBytes);
    *fileSize = (uint32_t)f_size(file);
    f_close(file);
    SRAM_FREE(file);
    if ((fileResult != FR_OK) || (readBytes != sizeof(wavHeader)) || (pcmResult != FR_OK) || (pcmBytes < sizeof(int16_t))) {
        return false;
    }

    riffCompare = memcmp(&wavHeader[0], "RIFF", 4);
    waveCompare = memcmp(&wavHeader[8], "WAVE", 4);
    dataCompare = memcmp(&wavHeader[36], "data", 4);
    infoOk = (riffCompare == 0) && (waveCompare == 0) && (dataCompare == 0);
    if (!infoOk) {
        return false;
    }

    *sampleRate = ReadLe32(&wavHeader[24]);
    *dataSize = ReadLe32(&wavHeader[40]);
    *minSample = g_micTestSamples[0];
    *maxSample = g_micTestSamples[0];
    for (uint32_t i = 1; i < (pcmBytes / sizeof(int16_t)); i++) {
        if (g_micTestSamples[i] < *minSample) {
            *minSample = g_micTestSamples[i];
        }
        if (g_micTestSamples[i] > *maxSample) {
            *maxSample = g_micTestSamples[i];
        }
    }
    return (*fileSize == (*dataSize + sizeof(wavHeader)));
}
