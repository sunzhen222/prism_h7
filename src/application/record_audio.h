#ifndef RECORD_AUDIO_H
#define RECORD_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

#define RECORD_AUDIO_DIRECTORY_PATH "0:/recordings"

typedef enum {
    RECORD_AUDIO_ERROR_NONE = 0,
    RECORD_AUDIO_ERROR_ARGUMENT = 1,
    RECORD_AUDIO_ERROR_STORAGE = 2,
    RECORD_AUDIO_ERROR_OPEN = 3,
    RECORD_AUDIO_ERROR_CAPTURE = 4,
    RECORD_AUDIO_ERROR_WRITE = 5,
    RECORD_AUDIO_ERROR_CLOSE = 6,
} RecordAudioError_t;

typedef enum {
    RECORD_AUDIO_PROCESS_CONTINUE = 0,
    RECORD_AUDIO_PROCESS_COMPLETE,
    RECORD_AUDIO_PROCESS_ERROR,
} RecordAudioProcessResult_t;

void RecordAudioInit(void);
bool RecordAudio(uint32_t durationMs, const char *filePath);
bool RecordAudioStart(const char *filePath, uint32_t maxDataSize);
RecordAudioProcessResult_t RecordAudioProcess(void);
bool RecordAudioPause(void);
bool RecordAudioResume(void);
bool RecordAudioStop(bool keepFile);
RecordAudioError_t RecordAudioGetLastError(void);

#endif
