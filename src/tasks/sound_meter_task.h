#ifndef SOUND_METER_TASK_H
#define SOUND_METER_TASK_H

#include <stdbool.h>
#include <stdint.h>

#ifndef SOUND_METER_LOG_ENABLE
#define SOUND_METER_LOG_ENABLE 0
#endif

typedef enum {
    SOUND_METER_FREQUENCY_A = 0,
    SOUND_METER_FREQUENCY_C,
    SOUND_METER_FREQUENCY_Z,
    SOUND_METER_FREQUENCY_COUNT,
} SoundMeterFrequencyWeighting_t;

typedef enum {
    SOUND_METER_TIME_FAST = 0,
    SOUND_METER_TIME_SLOW,
    SOUND_METER_TIME_COUNT,
} SoundMeterTimeWeighting_t;

typedef enum {
    SOUND_METER_STATE_STOPPED = 0,
    SOUND_METER_STATE_STARTING,
    SOUND_METER_STATE_RUNNING,
    SOUND_METER_STATE_ERROR,
} SoundMeterState_t;

typedef struct {
    SoundMeterState_t state;
    int16_t currentLevel;
    int16_t minLevel;
    int16_t maxLevel;
    int16_t leqLevel;
    uint32_t sequence;
    uint32_t micError;
} SoundMeterReading_t;

void CreateSoundMeterTask(void);
bool SoundMeterStart(SoundMeterFrequencyWeighting_t frequencyWeighting, SoundMeterTimeWeighting_t timeWeighting, int16_t calibration);
void SoundMeterStop(void);
void SoundMeterSetFrequencyWeighting(SoundMeterFrequencyWeighting_t frequencyWeighting);
void SoundMeterSetTimeWeighting(SoundMeterTimeWeighting_t timeWeighting);
void SoundMeterSetCalibration(int16_t calibration);
void SoundMeterResetStatistics(void);
bool SoundMeterGetReading(SoundMeterReading_t *reading);

#endif
