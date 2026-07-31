#include "sound_meter_task.h"

#include <stdio.h>
#include <string.h>

#include "cmsis_os2.h"
#include "drv_mic.h"
#include "user_assert.h"
#include "user_utils.h"

#define SOUND_METER_BUFFER_SAMPLES       2048
#define SOUND_METER_SAMPLE_RATE          48000
#define SOUND_METER_SAMPLE_RATE_TOLERANCE 1000
#define SOUND_METER_STREAM_TIMEOUT_MS    100
#define SOUND_METER_TASK_STACK_SIZE      (4 * 1024)
#define SOUND_METER_THREAD_FLAG_START    0x00000001
#define SOUND_METER_FAST_ALPHA           0.843102560825
#define SOUND_METER_SLOW_ALPHA           0.978892612643
#define SOUND_METER_A_GAIN               1.25824389963
#define SOUND_METER_C_GAIN               1.0071702109
#define SOUND_METER_Z_GAIN               1.00004985603
/* -26 dBFS peak at 94 dB SPL; RMS energy adds the sine crest factor. */
#define SOUND_METER_SPL_REFERENCE        1230
#define SOUND_METER_LEVEL_MIN            0
#define SOUND_METER_LEVEL_MAX            1300
#define SOUND_METER_FILTER_STAGE_COUNT   6
#define SOUND_METER_FILTER_WARMUP_BLOCKS 5
#define SOUND_METER_LOG_INTERVAL_BLOCKS  47

#if SOUND_METER_LOG_ENABLE
#define SOUND_METER_LOG(...) printf(__VA_ARGS__)
#else
#define SOUND_METER_LOG(...) do { } while (0)
#endif

typedef struct {
    double b0;
    double b1;
    double a1;
    double x1;
    double y1;
} SoundMeterFilterStage_t;

typedef struct {
    SoundMeterFrequencyWeighting_t frequencyWeighting;
    SoundMeterTimeWeighting_t timeWeighting;
    int16_t calibration;
    uint32_t configurationVersion;
    uint32_t resetVersion;
    bool requested;
} SoundMeterConfiguration_t;

typedef struct {
    SoundMeterFilterStage_t stages[SOUND_METER_FILTER_STAGE_COUNT];
    uint32_t stageCount;
    uint32_t configurationVersion;
    uint32_t resetVersion;
    uint32_t warmupBlocks;
    uint32_t logBlockCount;
    double gain;
    double timeWeightedEnergy;
    double leqEnergySum;
    uint64_t leqSampleCount;
    bool energyReady;
} SoundMeterRuntime_t;

__attribute__((section(".axi_ram.sound_meter"), aligned(32)))
static int16_t g_soundMeterBuffer[SOUND_METER_BUFFER_SAMPLES];

static void SoundMeterTask(void *argument);
static void RunSoundMeter(void);
static bool CopySoundMeterConfiguration(SoundMeterConfiguration_t *configuration);
static void ConfigureSoundMeterFilter(SoundMeterRuntime_t *runtime, SoundMeterFrequencyWeighting_t frequencyWeighting);
static void ResetSoundMeterRuntimeStatistics(SoundMeterRuntime_t *runtime);
static double ProcessSoundMeterFilter(SoundMeterRuntime_t *runtime, double sample);
static void ProcessSoundMeterBlock(SoundMeterRuntime_t *runtime, const SoundMeterConfiguration_t *configuration, const int16_t *samples, uint32_t sampleCount);
static int16_t ConvertEnergyToLevel(double energy, int16_t calibration);
static double Log10Positive(float value);
static void SetSoundMeterState(SoundMeterState_t state, uint32_t micError);
static void LockSoundMeter(void);
static void UnlockSoundMeter(void);

static const SoundMeterFilterStage_t g_soundMeterAFilter[] = {
    {0.998653613998, -0.998653613998, -0.997307227997, 0, 0},
    {0.998653613998, -0.998653613998, -0.997307227997, 0, 0},
    {0.993003447192, -0.993003447192, -0.986006894383, 0, 0},
    {0.95393180017, -0.95393180017, -0.90786360034, 0, 0},
    {0.443860385485, 0.443860385485, -0.11227922903, 0, 0},
    {0.443860385485, 0.443860385485, -0.11227922903, 0, 0},
};

static const SoundMeterFilterStage_t g_soundMeterCFilter[] = {
    {0.998653613998, -0.998653613998, -0.997307227997, 0, 0},
    {0.998653613998, -0.998653613998, -0.997307227997, 0, 0},
    {0.443860385485, 0.443860385485, -0.11227922903, 0, 0},
    {0.443860385485, 0.443860385485, -0.11227922903, 0, 0},
};

static const SoundMeterFilterStage_t g_soundMeterZFilter[] = {
    {0.999345929619, -0.999345929619, -0.998691859237, 0, 0},
};

static osThreadId_t g_soundMeterTaskId;
static osMutexId_t g_soundMeterMutex;
static SoundMeterConfiguration_t g_soundMeterConfiguration;
static SoundMeterReading_t g_soundMeterReading;

void CreateSoundMeterTask(void)
{
    const osThreadAttr_t taskAttributes = {
        .name = "SoundMeter",
        .stack_size = SOUND_METER_TASK_STACK_SIZE,
        .priority = osPriorityAboveNormal,
    };

    g_soundMeterMutex = osMutexNew(NULL);
    ASSERT(g_soundMeterMutex != NULL);
    g_soundMeterTaskId = osThreadNew(SoundMeterTask, NULL, &taskAttributes);
    ASSERT(g_soundMeterTaskId != NULL);
    SOUND_METER_LOG("sound meter task created\n");
}

bool SoundMeterStart(SoundMeterFrequencyWeighting_t frequencyWeighting, SoundMeterTimeWeighting_t timeWeighting, int16_t calibration)
{
    uint32_t flagResult;

    if ((frequencyWeighting >= SOUND_METER_FREQUENCY_COUNT) || (timeWeighting >= SOUND_METER_TIME_COUNT)) {
        return false;
    }
    LockSoundMeter();
    g_soundMeterConfiguration.frequencyWeighting = frequencyWeighting;
    g_soundMeterConfiguration.timeWeighting = timeWeighting;
    g_soundMeterConfiguration.calibration = calibration;
    g_soundMeterConfiguration.configurationVersion++;
    g_soundMeterConfiguration.resetVersion++;
    g_soundMeterConfiguration.requested = true;
    memset(&g_soundMeterReading, 0, sizeof(g_soundMeterReading));
    g_soundMeterReading.state = SOUND_METER_STATE_STARTING;
    UnlockSoundMeter();

    SOUND_METER_LOG("sound meter start requested, frequency=%u, time=%u, calibration=%d\n", (unsigned int)frequencyWeighting, (unsigned int)timeWeighting, calibration);
    flagResult = osThreadFlagsSet(g_soundMeterTaskId, SOUND_METER_THREAD_FLAG_START);
    if ((flagResult & osFlagsError) != 0) {
        SOUND_METER_LOG("sound meter start flag failed, result=0x%08lx\n", (unsigned long)flagResult);
    }
    return (flagResult & osFlagsError) == 0;
}

void SoundMeterStop(void)
{
    LockSoundMeter();
    g_soundMeterConfiguration.requested = false;
    UnlockSoundMeter();
    SOUND_METER_LOG("sound meter stop requested\n");
}

void SoundMeterSetFrequencyWeighting(SoundMeterFrequencyWeighting_t frequencyWeighting)
{
    if (frequencyWeighting >= SOUND_METER_FREQUENCY_COUNT) {
        return;
    }
    LockSoundMeter();
    g_soundMeterConfiguration.frequencyWeighting = frequencyWeighting;
    g_soundMeterConfiguration.configurationVersion++;
    g_soundMeterConfiguration.resetVersion++;
    g_soundMeterReading.sequence = 0;
    UnlockSoundMeter();
    SOUND_METER_LOG("sound meter frequency changed, frequency=%u\n", (unsigned int)frequencyWeighting);
}

void SoundMeterSetTimeWeighting(SoundMeterTimeWeighting_t timeWeighting)
{
    if (timeWeighting >= SOUND_METER_TIME_COUNT) {
        return;
    }
    LockSoundMeter();
    g_soundMeterConfiguration.timeWeighting = timeWeighting;
    g_soundMeterConfiguration.configurationVersion++;
    g_soundMeterConfiguration.resetVersion++;
    g_soundMeterReading.sequence = 0;
    UnlockSoundMeter();
    SOUND_METER_LOG("sound meter time changed, time=%u\n", (unsigned int)timeWeighting);
}

void SoundMeterSetCalibration(int16_t calibration)
{
    LockSoundMeter();
    g_soundMeterConfiguration.calibration = calibration;
    g_soundMeterConfiguration.resetVersion++;
    g_soundMeterReading.sequence = 0;
    UnlockSoundMeter();
    SOUND_METER_LOG("sound meter calibration changed, calibration=%d\n", calibration);
}

void SoundMeterResetStatistics(void)
{
    LockSoundMeter();
    g_soundMeterConfiguration.resetVersion++;
    g_soundMeterReading.sequence = 0;
    UnlockSoundMeter();
    SOUND_METER_LOG("sound meter statistics reset requested\n");
}

bool SoundMeterGetReading(SoundMeterReading_t *reading)
{
    if (reading == NULL) {
        return false;
    }
    LockSoundMeter();
    *reading = g_soundMeterReading;
    UnlockSoundMeter();
    return true;
}

static void SoundMeterTask(void *argument)
{
    uint32_t flags;

    UNUSED(argument);
    while (1) {
        flags = osThreadFlagsWait(SOUND_METER_THREAD_FLAG_START, osFlagsWaitAny, osWaitForever);
        if ((flags & osFlagsError) == 0) {
            RunSoundMeter();
        }
    }
}

static void RunSoundMeter(void)
{
    SoundMeterConfiguration_t configuration;
    SoundMeterRuntime_t runtime;
    uint32_t sampleOffset;
    uint32_t sampleCount;
    uint32_t micError;
    uint32_t sampleRate;
    bool sampleRateValid;
    bool requested;
    bool streamStarted;
    bool captureReady;
    bool streamStopped;

    requested = CopySoundMeterConfiguration(&configuration);
    if (!requested) {
        SOUND_METER_LOG("sound meter start ignored, request cleared\n");
        return;
    }
    sampleRate = MicGetSampleRate();
    SOUND_METER_LOG("sound meter mic clock=%lu hz, sample rate=%lu hz, buffer=%u samples\n", (unsigned long)MicGetClockFreq(), (unsigned long)sampleRate, SOUND_METER_BUFFER_SAMPLES);
    sampleRateValid = (sampleRate >= (SOUND_METER_SAMPLE_RATE - SOUND_METER_SAMPLE_RATE_TOLERANCE)) && (sampleRate <= (SOUND_METER_SAMPLE_RATE + SOUND_METER_SAMPLE_RATE_TOLERANCE));
    if (!sampleRateValid) {
        micError = MicGetLastError();
        SOUND_METER_LOG("sound meter sample rate invalid, expected=%u +/- %u hz, actual=%lu hz, mic error=%lu\n", SOUND_METER_SAMPLE_RATE, SOUND_METER_SAMPLE_RATE_TOLERANCE, (unsigned long)sampleRate, (unsigned long)micError);
        SetSoundMeterState(SOUND_METER_STATE_ERROR, micError);
        return;
    }
    memset(&runtime, 0, sizeof(runtime));
    ConfigureSoundMeterFilter(&runtime, configuration.frequencyWeighting);
    runtime.configurationVersion = configuration.configurationVersion;
    runtime.resetVersion = configuration.resetVersion;
    streamStarted = MicStartStream(g_soundMeterBuffer, SOUND_METER_BUFFER_SAMPLES);
    if (!streamStarted) {
        micError = MicGetLastError();
        SOUND_METER_LOG("sound meter stream start failed, mic error=%lu\n", (unsigned long)micError);
        SetSoundMeterState(SOUND_METER_STATE_ERROR, micError);
        return;
    }
    SOUND_METER_LOG("sound meter stream started\n");
    SetSoundMeterState(SOUND_METER_STATE_RUNNING, 0);

    while (requested) {
        captureReady = MicWaitStream(SOUND_METER_STREAM_TIMEOUT_MS, &sampleOffset, &sampleCount);
        if (!captureReady) {
            micError = MicGetLastError();
            SOUND_METER_LOG("sound meter stream wait failed, timeout=%u ms, mic error=%lu\n", SOUND_METER_STREAM_TIMEOUT_MS, (unsigned long)micError);
            SetSoundMeterState(SOUND_METER_STATE_ERROR, micError);
            break;
        }
        requested = CopySoundMeterConfiguration(&configuration);
        if (!requested) {
            break;
        }
        if (runtime.configurationVersion != configuration.configurationVersion) {
            SOUND_METER_LOG("sound meter filter updated, frequency=%u, version=%lu\n", (unsigned int)configuration.frequencyWeighting, (unsigned long)configuration.configurationVersion);
            ConfigureSoundMeterFilter(&runtime, configuration.frequencyWeighting);
            runtime.configurationVersion = configuration.configurationVersion;
        }
        if (runtime.resetVersion != configuration.resetVersion) {
            SOUND_METER_LOG("sound meter statistics reset, version=%lu\n", (unsigned long)configuration.resetVersion);
            ResetSoundMeterRuntimeStatistics(&runtime);
            runtime.resetVersion = configuration.resetVersion;
        }
        ProcessSoundMeterBlock(&runtime, &configuration, &g_soundMeterBuffer[sampleOffset], sampleCount);
        requested = CopySoundMeterConfiguration(&configuration);
    }

    streamStopped = MicStopStream();
    if (!streamStopped) {
        micError = MicGetLastError();
        SOUND_METER_LOG("sound meter stream stop failed, mic error=%lu\n", (unsigned long)micError);
        SetSoundMeterState(SOUND_METER_STATE_ERROR, micError);
        return;
    }
    SOUND_METER_LOG("sound meter stream stopped\n");
    LockSoundMeter();
    if (g_soundMeterReading.state != SOUND_METER_STATE_ERROR) {
        g_soundMeterReading.state = SOUND_METER_STATE_STOPPED;
    }
    UnlockSoundMeter();
}

static bool CopySoundMeterConfiguration(SoundMeterConfiguration_t *configuration)
{
    bool requested;

    LockSoundMeter();
    *configuration = g_soundMeterConfiguration;
    requested = g_soundMeterConfiguration.requested;
    UnlockSoundMeter();
    return requested;
}

static void ConfigureSoundMeterFilter(SoundMeterRuntime_t *runtime, SoundMeterFrequencyWeighting_t frequencyWeighting)
{
    memset(runtime->stages, 0, sizeof(runtime->stages));
    if (frequencyWeighting == SOUND_METER_FREQUENCY_A) {
        memcpy(runtime->stages, g_soundMeterAFilter, sizeof(g_soundMeterAFilter));
        runtime->stageCount = sizeof(g_soundMeterAFilter) / sizeof(g_soundMeterAFilter[0]);
        runtime->gain = SOUND_METER_A_GAIN;
    } else if (frequencyWeighting == SOUND_METER_FREQUENCY_C) {
        memcpy(runtime->stages, g_soundMeterCFilter, sizeof(g_soundMeterCFilter));
        runtime->stageCount = sizeof(g_soundMeterCFilter) / sizeof(g_soundMeterCFilter[0]);
        runtime->gain = SOUND_METER_C_GAIN;
    } else {
        memcpy(runtime->stages, g_soundMeterZFilter, sizeof(g_soundMeterZFilter));
        runtime->stageCount = sizeof(g_soundMeterZFilter) / sizeof(g_soundMeterZFilter[0]);
        runtime->gain = SOUND_METER_Z_GAIN;
    }
    ResetSoundMeterRuntimeStatistics(runtime);
    runtime->warmupBlocks = SOUND_METER_FILTER_WARMUP_BLOCKS;
}

static void ResetSoundMeterRuntimeStatistics(SoundMeterRuntime_t *runtime)
{
    runtime->timeWeightedEnergy = 0;
    runtime->leqEnergySum = 0;
    runtime->leqSampleCount = 0;
    runtime->logBlockCount = 0;
    runtime->energyReady = false;
}

static double ProcessSoundMeterFilter(SoundMeterRuntime_t *runtime, double sample)
{
    SoundMeterFilterStage_t *stage;
    double output;

    output = sample;
    for (uint32_t index = 0; index < runtime->stageCount; index++) {
        stage = &runtime->stages[index];
        sample = output;
        output = stage->b0 * sample + stage->b1 * stage->x1 - stage->a1 * stage->y1;
        stage->x1 = sample;
        stage->y1 = output;
    }
    return output * runtime->gain;
}

static void ProcessSoundMeterBlock(SoundMeterRuntime_t *runtime, const SoundMeterConfiguration_t *configuration, const int16_t *samples, uint32_t sampleCount)
{
    double energySum;
    double blockEnergy;
    double alpha;
    double sample;
    double filteredSample;
    int16_t currentLevel;
    int16_t leqLevel;

    energySum = 0;
    for (uint32_t index = 0; index < sampleCount; index++) {
        sample = (double)samples[index] / 32768.0;
        filteredSample = ProcessSoundMeterFilter(runtime, sample);
        energySum += filteredSample * filteredSample;
    }
    blockEnergy = energySum / sampleCount;
    if (runtime->warmupBlocks > 0) {
        runtime->warmupBlocks--;
        return;
    }
    if (configuration->timeWeighting == SOUND_METER_TIME_FAST) {
        alpha = SOUND_METER_FAST_ALPHA;
    } else {
        alpha = SOUND_METER_SLOW_ALPHA;
    }
    if (runtime->energyReady) {
        runtime->timeWeightedEnergy = alpha * runtime->timeWeightedEnergy + (1.0 - alpha) * blockEnergy;
    } else {
        runtime->timeWeightedEnergy = blockEnergy;
        runtime->energyReady = true;
    }
    runtime->leqEnergySum += energySum;
    runtime->leqSampleCount += sampleCount;
    currentLevel = ConvertEnergyToLevel(runtime->timeWeightedEnergy, configuration->calibration);
    leqLevel = ConvertEnergyToLevel(runtime->leqEnergySum / runtime->leqSampleCount, configuration->calibration);

    LockSoundMeter();
    if ((configuration->configurationVersion != g_soundMeterConfiguration.configurationVersion) || (configuration->resetVersion != g_soundMeterConfiguration.resetVersion)) {
        UnlockSoundMeter();
        return;
    }
    if (g_soundMeterReading.sequence == 0) {
        g_soundMeterReading.minLevel = currentLevel;
        g_soundMeterReading.maxLevel = currentLevel;
    } else {
        if (currentLevel < g_soundMeterReading.minLevel) {
            g_soundMeterReading.minLevel = currentLevel;
        }
        if (currentLevel > g_soundMeterReading.maxLevel) {
            g_soundMeterReading.maxLevel = currentLevel;
        }
    }
    g_soundMeterReading.currentLevel = currentLevel;
    g_soundMeterReading.leqLevel = leqLevel;
    g_soundMeterReading.sequence++;
    UnlockSoundMeter();

    runtime->logBlockCount++;
    if (runtime->logBlockCount >= SOUND_METER_LOG_INTERVAL_BLOCKS) {
        runtime->logBlockCount = 0;
        SOUND_METER_LOG("sound meter level=%d.%d db, leq=%d.%d db, samples=%llu\n", currentLevel / 10, currentLevel % 10, leqLevel / 10, leqLevel % 10, (unsigned long long)runtime->leqSampleCount);
    }
}

static int16_t ConvertEnergyToLevel(double energy, int16_t calibration)
{
    double level;
    int32_t roundedLevel;

    if (energy <= 0) {
        return SOUND_METER_LEVEL_MIN;
    }
    level = 100.0 * Log10Positive((float)energy) + SOUND_METER_SPL_REFERENCE + calibration;
    if (level >= 0) {
        roundedLevel = (int32_t)(level + 0.5);
    } else {
        roundedLevel = (int32_t)(level - 0.5);
    }
    if (roundedLevel < SOUND_METER_LEVEL_MIN) {
        roundedLevel = SOUND_METER_LEVEL_MIN;
    }
    if (roundedLevel > SOUND_METER_LEVEL_MAX) {
        roundedLevel = SOUND_METER_LEVEL_MAX;
    }
    return (int16_t)roundedLevel;
}

static double Log10Positive(float value)
{
    union {
        float value;
        uint32_t bits;
    } converter;
    int32_t exponent;
    double mantissa;
    double ratio;
    double ratioSquared;
    double naturalLog;
    double term;

    converter.value = value;
    exponent = (int32_t)((converter.bits >> 23) & 0xff) - 127;
    converter.bits = (converter.bits & 0x007fffff) | 0x3f800000;
    mantissa = converter.value;
    ratio = (mantissa - 1.0) / (mantissa + 1.0);
    ratioSquared = ratio * ratio;
    term = ratio;
    naturalLog = term;
    term *= ratioSquared;
    naturalLog += term / 3.0;
    term *= ratioSquared;
    naturalLog += term / 5.0;
    term *= ratioSquared;
    naturalLog += term / 7.0;
    term *= ratioSquared;
    naturalLog += term / 9.0;
    naturalLog = naturalLog * 2.0 + exponent * 0.6931471805599453;
    return naturalLog * 0.4342944819032518;
}

static void SetSoundMeterState(SoundMeterState_t state, uint32_t micError)
{
    LockSoundMeter();
    g_soundMeterReading.state = state;
    g_soundMeterReading.micError = micError;
    UnlockSoundMeter();
    SOUND_METER_LOG("sound meter state=%u, mic error=%lu\n", (unsigned int)state, (unsigned long)micError);
}

static void LockSoundMeter(void)
{
    osStatus_t status;

    status = osMutexAcquire(g_soundMeterMutex, osWaitForever);
    ASSERT(status == osOK);
}

static void UnlockSoundMeter(void)
{
    osStatus_t status;

    status = osMutexRelease(g_soundMeterMutex);
    ASSERT(status == osOK);
}
