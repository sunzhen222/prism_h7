#include "mic_test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "drv_mic.h"
#include "test_cmd.h"

#define MIC_TEST_SAMPLE_COUNT 1024
#define MIC_TEST_TIMEOUT_MS   1000
#define MIC_TEST_PRINT_COUNT  32

__attribute__((section(".d2_ram"), aligned(32)))
static int16_t g_micTestSamples[MIC_TEST_SAMPLE_COUNT];

static void MicTestFunc(int argc, char *argv[]);
static void MicCaptureTest(void);

void MicTestInit(void)
{
    RegisterTestCmd("mic", MicTestFunc);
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
