#include "play_music.h"

#include <string.h>

#include "SDL2/SDL.h"

#define SIMULATOR_MUSIC_TRACK_COUNT 5

static const PlayMusicTrack_t g_simulatorTracks[] = {
    {"demo/cloud.mp3", "夜空中最亮的星", "cloud", "逃跑计划", "世界", 215},
    {"demo/sea.mp3", "Ocean Waves", "sea", "The Pocket Band", "Blue", 188},
    {"demo/road.mp3", "Long Road", "road", "Cipher Node", "Signals", 242},
    {"demo/light.mp3", "City Lights", "light", "LVGL", "Night Drive", 196},
    {"demo/home.mp3", "Coming Home", "home", "The Pocket Band", "Blue", 221},
};

static uint32_t g_simulatorTrackCount = SIMULATOR_MUSIC_TRACK_COUNT;
static uint32_t g_simulatorCurrentTrack;
static uint32_t g_simulatorPlayStartTick;
static uint32_t g_simulatorStartSeconds;
static uint32_t g_simulatorPauseTick;
static uint32_t g_simulatorPausedDuration;
static uint8_t g_simulatorVolume = 70;
static PlayMusicState_t g_simulatorMusicState;

void PlayMusicInit(void)
{
    g_simulatorTrackCount = SIMULATOR_MUSIC_TRACK_COUNT;
    g_simulatorCurrentTrack = 0;
    g_simulatorMusicState = PLAY_MUSIC_STOPPED;
}

bool PlayMusicRefreshTracks(void)
{
    g_simulatorTrackCount = SIMULATOR_MUSIC_TRACK_COUNT;
    return true;
}

void PlayMusicClearTracks(void)
{
    g_simulatorTrackCount = 0;
    g_simulatorCurrentTrack = 0;
    g_simulatorMusicState = PLAY_MUSIC_STOPPED;
}

uint32_t PlayMusicGetTrackCount(void)
{
    return g_simulatorTrackCount;
}

bool PlayMusicGetTrack(uint32_t index, PlayMusicTrack_t *track)
{
    if ((track == NULL) || (index >= g_simulatorTrackCount)) {
        return false;
    }

    memcpy(track, &g_simulatorTracks[index], sizeof(*track));
    return true;
}

bool PlayMusicGetCurrentTrack(PlayMusicTrack_t *track)
{
    return PlayMusicGetTrack(g_simulatorCurrentTrack, track);
}

uint32_t PlayMusicGetCurrentIndex(void)
{
    return g_simulatorCurrentTrack;
}

bool PlayMusicPlay(uint32_t index)
{
    if (index >= g_simulatorTrackCount) {
        return false;
    }

    g_simulatorCurrentTrack = index;
    g_simulatorPlayStartTick = SDL_GetTicks();
    g_simulatorStartSeconds = 0;
    g_simulatorPauseTick = 0;
    g_simulatorPausedDuration = 0;
    g_simulatorMusicState = PLAY_MUSIC_PLAYING;
    return true;
}

bool PlayMusicPlayCurrent(void)
{
    return PlayMusicPlay(g_simulatorCurrentTrack);
}

bool PlayMusicPlayNext(void)
{
    uint32_t nextTrack;

    if (g_simulatorTrackCount == 0) {
        return false;
    }
    nextTrack = (g_simulatorCurrentTrack + 1) % g_simulatorTrackCount;
    return PlayMusicPlay(nextTrack);
}

bool PlayMusicPlayPrevious(void)
{
    uint32_t previousTrack;

    if (g_simulatorTrackCount == 0) {
        return false;
    }
    if (g_simulatorCurrentTrack == 0) {
        previousTrack = g_simulatorTrackCount - 1;
    } else {
        previousTrack = g_simulatorCurrentTrack - 1;
    }
    return PlayMusicPlay(previousTrack);
}

void PlayMusicPause(void)
{
    if (g_simulatorMusicState != PLAY_MUSIC_PLAYING) {
        return;
    }
    g_simulatorPauseTick = SDL_GetTicks();
    g_simulatorMusicState = PLAY_MUSIC_PAUSED;
}

void PlayMusicResume(void)
{
    uint32_t tick;

    if (g_simulatorMusicState != PLAY_MUSIC_PAUSED) {
        return;
    }
    tick = SDL_GetTicks();
    g_simulatorPausedDuration += tick - g_simulatorPauseTick;
    g_simulatorMusicState = PLAY_MUSIC_PLAYING;
}

void PlayMusicStop(void)
{
    g_simulatorMusicState = PLAY_MUSIC_STOPPED;
    g_simulatorStartSeconds = 0;
}

PlayMusicState_t PlayMusicGetState(void)
{
    return g_simulatorMusicState;
}

uint32_t PlayMusicGetElapsedSeconds(void)
{
    uint32_t tick;

    if (g_simulatorMusicState == PLAY_MUSIC_STOPPED) {
        return 0;
    }
    if (g_simulatorMusicState == PLAY_MUSIC_PAUSED) {
        tick = g_simulatorPauseTick;
    } else {
        tick = SDL_GetTicks();
    }
    return g_simulatorStartSeconds +
           (tick - g_simulatorPlayStartTick -
            g_simulatorPausedDuration) / 1000;
}

bool PlayMusicSeek(uint32_t elapsedSeconds)
{
    PlayMusicTrack_t track;
    uint32_t tick;
    bool found;

    found = PlayMusicGetCurrentTrack(&track);
    if (!found || (track.durationSeconds == 0)) {
        return false;
    }
    if (elapsedSeconds >= track.durationSeconds) {
        elapsedSeconds = track.durationSeconds - 1;
    }

    tick = SDL_GetTicks();
    g_simulatorPlayStartTick = tick;
    g_simulatorStartSeconds = elapsedSeconds;
    g_simulatorPauseTick = 0;
    g_simulatorPausedDuration = 0;
    g_simulatorMusicState = PLAY_MUSIC_PLAYING;
    return true;
}

void PlayMusicSetVolume(uint8_t volume)
{
    if (volume > 100) {
        volume = 100;
    }
    g_simulatorVolume = volume;
}

uint8_t PlayMusicGetVolume(void)
{
    return g_simulatorVolume;
}

void PlayMusicPlaybackStarted(const char *path, uint32_t elapsedSeconds)
{
    (void)path;
    g_simulatorPlayStartTick = SDL_GetTicks();
    g_simulatorStartSeconds = elapsedSeconds;
    g_simulatorMusicState = PLAY_MUSIC_PLAYING;
}

void PlayMusicPlaybackStopped(const char *path, bool completed)
{
    (void)path;
    g_simulatorMusicState = PLAY_MUSIC_STOPPED;
    g_simulatorStartSeconds = 0;
    if (completed) {
        PlayMusicPlayNext();
    }
}
