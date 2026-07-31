#ifndef AUDIO_TASK_H
#define AUDIO_TASK_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    AUDIO_TASK_RECORD_IDLE = 0,
    AUDIO_TASK_RECORD_QUEUED,
    AUDIO_TASK_RECORDING,
    AUDIO_TASK_RECORD_PAUSED,
    AUDIO_TASK_RECORD_COMPLETED,
    AUDIO_TASK_RECORD_SPACE_LIMIT,
    AUDIO_TASK_RECORD_CANCELED,
    AUDIO_TASK_RECORD_ERROR,
} AudioTaskRecordState_t;

void CreateAudioTask(void);
bool AudioTaskPlay(const char *path);
bool AudioTaskPlayFrom(const char *path, uint32_t elapsedSeconds, uint32_t fileOffset);
bool AudioTaskPlayFlashMaxVolume(uint32_t flashAddress, uint32_t size);
bool AudioTaskPlayWavMaxVolume(const char *path, uint32_t elapsedDeciseconds);
bool AudioTaskRecord(const char *path, uint32_t maxDataSize);
void AudioTaskPause(void);
void AudioTaskResume(void);
void AudioTaskStop(void);
void AudioTaskRecordStop(bool keepFile);
bool AudioTaskStopAndWait(uint32_t timeout);
AudioTaskRecordState_t AudioTaskGetRecordState(void);

#endif
