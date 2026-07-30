#ifndef _MUSIC_TASK_H
#define _MUSIC_TASK_H

#include <stdbool.h>
#include <stdint.h>

void CreateMusicTask(void);
bool MusicTaskPlay(const char *path);
bool MusicTaskPlayFrom(const char *path, uint32_t elapsedSeconds, uint32_t fileOffset);
bool MusicTaskPlayFlash(uint32_t flashAddress, uint32_t size);
void MusicTaskPause(void);
void MusicTaskResume(void);
void MusicTaskStop(void);
bool MusicTaskStopAndWait(uint32_t timeout);

#endif
