#ifndef PLAY_MUSIC_H
#define PLAY_MUSIC_H

#include <stdbool.h>
#include <stdint.h>

#define PLAY_MUSIC_PATH_LENGTH   266
#define PLAY_MUSIC_TITLE_LENGTH  64
#define PLAY_MUSIC_FILE_NAME_LENGTH 256
#define PLAY_MUSIC_ARTIST_LENGTH 48
#define PLAY_MUSIC_ALBUM_LENGTH  48

typedef enum {
    PLAY_MUSIC_STOPPED = 0,
    PLAY_MUSIC_PLAYING,
    PLAY_MUSIC_PAUSED,
} PlayMusicState_t;

typedef struct {
    char path[PLAY_MUSIC_PATH_LENGTH];
    char title[PLAY_MUSIC_TITLE_LENGTH];
    char fileName[PLAY_MUSIC_FILE_NAME_LENGTH];
    char artist[PLAY_MUSIC_ARTIST_LENGTH];
    char album[PLAY_MUSIC_ALBUM_LENGTH];
    uint32_t durationSeconds;
} PlayMusicTrack_t;

void PlayMusicInit(void);
bool PlayMusicRefreshTracks(void);
void PlayMusicClearTracks(void);
uint32_t PlayMusicGetTrackCount(void);
bool PlayMusicGetTrack(uint32_t index, PlayMusicTrack_t *track);
bool PlayMusicGetCurrentTrack(PlayMusicTrack_t *track);
uint32_t PlayMusicGetCurrentIndex(void);
bool PlayMusicPlay(uint32_t index);
bool PlayMusicPlayCurrent(void);
bool PlayMusicPlayNext(void);
bool PlayMusicPlayPrevious(void);
void PlayMusicPause(void);
void PlayMusicResume(void);
void PlayMusicStop(void);
PlayMusicState_t PlayMusicGetState(void);
uint32_t PlayMusicGetElapsedSeconds(void);
bool PlayMusicSeek(uint32_t elapsedSeconds);
void PlayMusicSetVolume(uint8_t volume);
uint8_t PlayMusicGetVolume(void);

void PlayMusicPlaybackStarted(const char *path, uint32_t elapsedSeconds);
void PlayMusicPlaybackStopped(const char *path, bool completed);

#endif
