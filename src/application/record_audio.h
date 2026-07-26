#ifndef RECORD_AUDIO_H
#define RECORD_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    RECORD_AUDIO_ERROR_NONE = 0,
    RECORD_AUDIO_ERROR_ARGUMENT = 1,
    RECORD_AUDIO_ERROR_STORAGE = 2,
    RECORD_AUDIO_ERROR_OPEN = 3,
    RECORD_AUDIO_ERROR_CAPTURE = 4,
    RECORD_AUDIO_ERROR_WRITE = 5,
    RECORD_AUDIO_ERROR_CLOSE = 6,
} RecordAudioError_t;

bool RecordAudio(uint32_t durationMs, const char *filePath);
RecordAudioError_t RecordAudioGetLastError(void);

#endif
