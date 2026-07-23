#include "play_music.h"

#include <stdio.h>
#include <string.h>

#include "background_task.h"
#include "cmsis_os2.h"
#include "ff.h"
#include "user_assert.h"
#include "user_fs.h"
#include "user_memory.h"

#define PLAY_MUSIC_MAX_TRACKS     32
#define PLAY_MUSIC_SCAN_DEPTH     8
#define PLAY_MUSIC_SD_ROOT        "1:"
#define PLAY_MUSIC_TEXT_STRIDE    (PLAY_MUSIC_PATH_LENGTH + \
                                   PLAY_MUSIC_TITLE_LENGTH + \
                                   PLAY_MUSIC_ARTIST_LENGTH + \
                                   PLAY_MUSIC_ALBUM_LENGTH)
#define PLAY_MUSIC_DEFAULT_VOLUME 70

typedef struct PlayMusicNode {
    struct PlayMusicNode *next;
    char *path;
    char *title;
    char *artist;
    char *album;
    uint32_t durationSeconds;
} PlayMusicNode_t;

static bool ScanDirectory(const char *path, uint32_t depth,
                          char paths[][PLAY_MUSIC_PATH_LENGTH],
                          uint32_t *trackCount);
static bool IsMp3File(const char *name);
static bool JoinPath(char *destination, size_t destinationSize,
                     const char *directory, const char *name);
static void CopyText(char *destination, size_t destinationSize,
                     const char *source);
static PlayMusicNode_t *GetTrackNode(uint32_t index);
static void CopyTrack(const PlayMusicNode_t *node, PlayMusicTrack_t *track);
static void SetTrackFallback(PlayMusicNode_t *node);
static void ReadTrackMetadata(PlayMusicNode_t *node);
static uint32_t DecodeSyncSafe(const uint8_t *bytes);
static uint32_t DecodeBigEndian(const uint8_t *bytes);
static void DecodeId3Text(const uint8_t *data, uint32_t dataLength,
                          char *text, size_t textLength);
static void FreeTrackList(void);
static void LockMusic(void);
static void UnlockMusic(void);

static osMutexId_t g_musicMutex;
static PlayMusicNode_t *g_trackNodes;
static char *g_trackText;
static uint32_t g_trackCount;
static uint32_t g_currentTrack;
static uint32_t g_playStartTick;
static uint32_t g_pausedTick;
static uint32_t g_pausedDuration;
static uint8_t g_volume = PLAY_MUSIC_DEFAULT_VOLUME;
static PlayMusicState_t g_musicState;

void PlayMusicInit(void)
{
    g_musicMutex = osMutexNew(NULL);
    ASSERT(g_musicMutex != NULL);
}

bool PlayMusicRefreshTracks(void)
{
    char (*paths)[PLAY_MUSIC_PATH_LENGTH];
    PlayMusicNode_t *nodes;
    char *text;
    uint32_t trackCount = 0;
    bool scanOk;

    paths = EXT_MALLOC(sizeof(*paths) * PLAY_MUSIC_MAX_TRACKS);
    scanOk = ScanDirectory(PLAY_MUSIC_SD_ROOT, 0, paths, &trackCount);
    if (!scanOk) {
        EXT_FREE(paths);
        return false;
    }

    nodes = NULL;
    text = NULL;
    if (trackCount > 0) {
        nodes = SRAM_MALLOC(sizeof(*nodes) * trackCount);
        text = EXT_MALLOC(PLAY_MUSIC_TEXT_STRIDE * trackCount);
        memset(nodes, 0, sizeof(*nodes) * trackCount);
        memset(text, 0, PLAY_MUSIC_TEXT_STRIDE * trackCount);

        for (uint32_t index = 0; index < trackCount; index++) {
            char *trackText = text + PLAY_MUSIC_TEXT_STRIDE * index;

            nodes[index].path = trackText;
            nodes[index].title = trackText + PLAY_MUSIC_PATH_LENGTH;
            nodes[index].artist = nodes[index].title +
                                  PLAY_MUSIC_TITLE_LENGTH;
            nodes[index].album = nodes[index].artist +
                                 PLAY_MUSIC_ARTIST_LENGTH;
            nodes[index].next = index + 1 < trackCount ?
                                &nodes[index + 1] : NULL;
            CopyText(nodes[index].path, PLAY_MUSIC_PATH_LENGTH,
                     paths[index]);
            SetTrackFallback(&nodes[index]);
            ReadTrackMetadata(&nodes[index]);
        }
    }
    EXT_FREE(paths);

    LockMusic();
    FreeTrackList();
    g_trackNodes = nodes;
    g_trackText = text;
    g_trackCount = trackCount;
    if (g_currentTrack >= g_trackCount) {
        g_currentTrack = 0;
    }
    UnlockMusic();

    printf("music tracks refreshed, count=%lu\n",
           (unsigned long)trackCount);
    return true;
}

void PlayMusicClearTracks(void)
{
    PlayMusicStop();
    LockMusic();
    FreeTrackList();
    g_currentTrack = 0;
    UnlockMusic();
}

uint32_t PlayMusicGetTrackCount(void)
{
    uint32_t trackCount;

    LockMusic();
    trackCount = g_trackCount;
    UnlockMusic();
    return trackCount;
}

bool PlayMusicGetTrack(uint32_t index, PlayMusicTrack_t *track)
{
    PlayMusicNode_t *node;
    bool found;

    if (track == NULL) {
        return false;
    }

    LockMusic();
    node = GetTrackNode(index);
    found = node != NULL;
    if (found) {
        CopyTrack(node, track);
    }
    UnlockMusic();
    return found;
}

bool PlayMusicGetCurrentTrack(PlayMusicTrack_t *track)
{
    uint32_t currentTrack;

    currentTrack = PlayMusicGetCurrentIndex();
    return PlayMusicGetTrack(currentTrack, track);
}

uint32_t PlayMusicGetCurrentIndex(void)
{
    uint32_t currentTrack;

    LockMusic();
    currentTrack = g_currentTrack;
    UnlockMusic();
    return currentTrack;
}

bool PlayMusicPlay(uint32_t index)
{
    PlayMusicNode_t *node;
    char path[PLAY_MUSIC_PATH_LENGTH];
    bool sent;

    LockMusic();
    node = GetTrackNode(index);
    if (node == NULL) {
        UnlockMusic();
        return false;
    }
    CopyText(path, sizeof(path), node->path);
    g_currentTrack = index;
    UnlockMusic();

    sent = SendBackgroundMp3Play(path);
    return sent;
}

bool PlayMusicPlayCurrent(void)
{
    uint32_t currentTrack;

    currentTrack = PlayMusicGetCurrentIndex();
    return PlayMusicPlay(currentTrack);
}

bool PlayMusicPlayNext(void)
{
    uint32_t nextTrack;
    uint32_t trackCount;

    LockMusic();
    trackCount = g_trackCount;
    if (trackCount == 0) {
        UnlockMusic();
        return false;
    }
    nextTrack = (g_currentTrack + 1) % trackCount;
    UnlockMusic();
    return PlayMusicPlay(nextTrack);
}

bool PlayMusicPlayPrevious(void)
{
    uint32_t previousTrack;

    LockMusic();
    if (g_trackCount == 0) {
        UnlockMusic();
        return false;
    }
    if (g_currentTrack == 0) {
        previousTrack = g_trackCount - 1;
    } else {
        previousTrack = g_currentTrack - 1;
    }
    UnlockMusic();
    return PlayMusicPlay(previousTrack);
}

void PlayMusicPause(void)
{
    uint32_t tick;

    tick = osKernelGetTickCount();
    LockMusic();
    if (g_musicState == PLAY_MUSIC_PLAYING) {
        g_musicState = PLAY_MUSIC_PAUSED;
        g_pausedTick = tick;
        BackgroundMp3Pause();
    }
    UnlockMusic();
}

void PlayMusicResume(void)
{
    uint32_t tick;

    tick = osKernelGetTickCount();
    LockMusic();
    if (g_musicState == PLAY_MUSIC_PAUSED) {
        g_musicState = PLAY_MUSIC_PLAYING;
        g_pausedDuration += tick - g_pausedTick;
        BackgroundMp3Resume();
    }
    UnlockMusic();
}

void PlayMusicStop(void)
{
    BackgroundMp3Stop();
    LockMusic();
    g_musicState = PLAY_MUSIC_STOPPED;
    UnlockMusic();
}

PlayMusicState_t PlayMusicGetState(void)
{
    PlayMusicState_t state;

    LockMusic();
    state = g_musicState;
    UnlockMusic();
    return state;
}

uint32_t PlayMusicGetElapsedSeconds(void)
{
    uint32_t elapsedTicks;
    uint32_t tick;

    tick = osKernelGetTickCount();
    LockMusic();
    if (g_musicState == PLAY_MUSIC_PAUSED) {
        tick = g_pausedTick;
    }
    if (g_musicState == PLAY_MUSIC_STOPPED) {
        elapsedTicks = 0;
    } else {
        elapsedTicks = tick - g_playStartTick - g_pausedDuration;
    }
    UnlockMusic();
    return elapsedTicks / 1000;
}

void PlayMusicSetVolume(uint8_t volume)
{
    if (volume > 100) {
        volume = 100;
    }
    g_volume = volume;
}

uint8_t PlayMusicGetVolume(void)
{
    return g_volume;
}

void PlayMusicPlaybackStarted(const char *path)
{
    uint32_t tick;

    (void)path;
    tick = osKernelGetTickCount();
    LockMusic();
    g_playStartTick = tick;
    g_pausedTick = 0;
    g_pausedDuration = 0;
    g_musicState = PLAY_MUSIC_PLAYING;
    UnlockMusic();
}

void PlayMusicPlaybackStopped(const char *path, bool completed)
{
    bool playNext;

    (void)path;
    LockMusic();
    g_musicState = PLAY_MUSIC_STOPPED;
    playNext = completed && (g_trackCount > 0);
    UnlockMusic();

    if (playNext) {
        PlayMusicPlayNext();
    }
}

static bool ScanDirectory(const char *path, uint32_t depth,
                          char paths[][PLAY_MUSIC_PATH_LENGTH],
                          uint32_t *trackCount)
{
    DIR directory;
    FILINFO fileInfo;
    FRESULT result;
    char childPath[PLAY_MUSIC_PATH_LENGTH];
    bool scanOk;
    bool mp3File;
    bool pathJoined;

    result = f_opendir(&directory, path);
    if (result != FR_OK) {
        return false;
    }

    for (;;) {
        if (*trackCount >= PLAY_MUSIC_MAX_TRACKS) {
            break;
        }
        result = f_readdir(&directory, &fileInfo);
        if ((result != FR_OK) || (fileInfo.fname[0] == '\0')) {
            break;
        }
        if (fileInfo.fname[0] == '.') {
            continue;
        }
        if ((fileInfo.fattrib & (AM_HID | AM_SYS)) != 0) {
            continue;
        }

        pathJoined = JoinPath(childPath, sizeof(childPath), path,
                              fileInfo.fname);
        if (!pathJoined) {
            printf("music path too long, name=%s\n", fileInfo.fname);
            continue;
        }
        if ((fileInfo.fattrib & AM_DIR) != 0) {
            if (depth < PLAY_MUSIC_SCAN_DEPTH) {
                scanOk = ScanDirectory(childPath, depth + 1, paths,
                                       trackCount);
                if (!scanOk) {
                    printf("music directory scan failed, path=%s\n",
                           childPath);
                }
            }
            continue;
        }

        mp3File = IsMp3File(fileInfo.fname);
        if (!mp3File) {
            continue;
        }
        CopyText(paths[*trackCount], PLAY_MUSIC_PATH_LENGTH, childPath);
        (*trackCount)++;
        if (*trackCount >= PLAY_MUSIC_MAX_TRACKS) {
            break;
        }
    }

    f_closedir(&directory);
    return result == FR_OK;
}

static bool IsMp3File(const char *name)
{
    size_t length;
    char first;
    char second;
    char third;

    length = strlen(name);
    if (length < 4) {
        return false;
    }
    if (name[length - 4] != '.') {
        return false;
    }
    first = name[length - 3] | 0x20;
    second = name[length - 2] | 0x20;
    third = name[length - 1] | 0x20;
    return (first == 'm') && (second == 'p') && (third == '3');
}

static bool JoinPath(char *destination, size_t destinationSize,
                     const char *directory, const char *name)
{
    size_t directoryLength;
    size_t nameLength;
    size_t separatorLength;

    directoryLength = strlen(directory);
    nameLength = strlen(name);
    separatorLength = 1;
    if ((directoryLength > 0) &&
            (directory[directoryLength - 1] == '/')) {
        separatorLength = 0;
    }
    if (directoryLength + separatorLength + nameLength + 1 >
            destinationSize) {
        return false;
    }

    memcpy(destination, directory, directoryLength);
    if (separatorLength > 0) {
        destination[directoryLength] = '/';
    }
    memcpy(destination + directoryLength + separatorLength, name,
           nameLength + 1);
    return true;
}

static void CopyText(char *destination, size_t destinationSize,
                     const char *source)
{
    size_t index = 0;

    if (destinationSize == 0) {
        return;
    }
    while ((index + 1 < destinationSize) && (source[index] != '\0')) {
        destination[index] = source[index];
        index++;
    }
    destination[index] = '\0';
}

static PlayMusicNode_t *GetTrackNode(uint32_t index)
{
    PlayMusicNode_t *node;
    uint32_t currentIndex = 0;

    node = g_trackNodes;
    while ((node != NULL) && (currentIndex < index)) {
        node = node->next;
        currentIndex++;
    }
    return node;
}

static void CopyTrack(const PlayMusicNode_t *node, PlayMusicTrack_t *track)
{
    CopyText(track->path, sizeof(track->path), node->path);
    CopyText(track->title, sizeof(track->title), node->title);
    CopyText(track->artist, sizeof(track->artist), node->artist);
    CopyText(track->album, sizeof(track->album), node->album);
    track->durationSeconds = node->durationSeconds;
}

static void SetTrackFallback(PlayMusicNode_t *node)
{
    const char *fileName;
    size_t titleLength;

    fileName = node->path;
    titleLength = 0;
    while (node->path[titleLength] != '\0') {
        if (node->path[titleLength] == '/') {
            fileName = &node->path[titleLength + 1];
        }
        titleLength++;
    }
    CopyText(node->title, PLAY_MUSIC_TITLE_LENGTH, fileName);
    titleLength = 0;
    while (node->title[titleLength] != '\0') {
        titleLength++;
    }
    if ((titleLength > 4) && (node->title[titleLength - 4] == '.')) {
        node->title[titleLength - 4] = '\0';
    }
    CopyText(node->artist, PLAY_MUSIC_ARTIST_LENGTH, "unknown artist");
    CopyText(node->album, PLAY_MUSIC_ALBUM_LENGTH, "unknown album");
}

static void ReadTrackMetadata(PlayMusicNode_t *node)
{
    FIL file;
    FRESULT fileResult;
    UINT readBytes;
    uint8_t header[10];
    uint8_t textData[128];
    uint32_t tagSize;
    uint32_t offset;
    uint8_t version;
    bool id3Header;

    fileResult = f_open(&file, node->path, FA_READ);
    if (fileResult != FR_OK) {
        return;
    }
    fileResult = f_read(&file, header, sizeof(header), &readBytes);
    id3Header = false;
    if ((fileResult == FR_OK) && (readBytes == sizeof(header))) {
        id3Header = memcmp(header, "ID3", 3) == 0;
    }
    if ((fileResult != FR_OK) || (readBytes != sizeof(header)) ||
            !id3Header) {
        f_close(&file);
        return;
    }

    version = header[3];
    tagSize = DecodeSyncSafe(&header[6]);
    offset = 10;
    while ((offset + 10 <= tagSize + 10) && (offset < 65536)) {
        uint32_t frameSize;
        char *destination;
        size_t destinationLength;
        bool titleFrame;
        bool artistFrame;
        bool albumFrame;

        fileResult = f_lseek(&file, offset);
        if (fileResult != FR_OK) {
            break;
        }
        fileResult = f_read(&file, header, sizeof(header), &readBytes);
        if ((fileResult != FR_OK) || (readBytes != sizeof(header)) ||
                (header[0] == 0)) {
            break;
        }
        if (version == 4) {
            frameSize = DecodeSyncSafe(&header[4]);
        } else {
            frameSize = DecodeBigEndian(&header[4]);
        }
        if (frameSize == 0) {
            break;
        }

        titleFrame = memcmp(header, "TIT2", 4) == 0;
        artistFrame = memcmp(header, "TPE1", 4) == 0;
        albumFrame = memcmp(header, "TALB", 4) == 0;
        destination = NULL;
        destinationLength = 0;
        if (titleFrame) {
            destination = node->title;
            destinationLength = PLAY_MUSIC_TITLE_LENGTH;
        } else if (artistFrame) {
            destination = node->artist;
            destinationLength = PLAY_MUSIC_ARTIST_LENGTH;
        } else if (albumFrame) {
            destination = node->album;
            destinationLength = PLAY_MUSIC_ALBUM_LENGTH;
        }
        if (destination != NULL) {
            uint32_t textLength;

            textLength = frameSize;
            if (textLength > sizeof(textData)) {
                textLength = sizeof(textData);
            }
            fileResult = f_read(&file, textData, textLength, &readBytes);
            if ((fileResult == FR_OK) && (readBytes == textLength)) {
                DecodeId3Text(textData, textLength, destination,
                              destinationLength);
            }
        }
        offset += 10 + frameSize;
    }
    f_close(&file);
}

static uint32_t DecodeSyncSafe(const uint8_t *bytes)
{
    return ((uint32_t)(bytes[0] & 0x7f) << 21) |
           ((uint32_t)(bytes[1] & 0x7f) << 14) |
           ((uint32_t)(bytes[2] & 0x7f) << 7) |
           (uint32_t)(bytes[3] & 0x7f);
}

static uint32_t DecodeBigEndian(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) | (uint32_t)bytes[3];
}

static void DecodeId3Text(const uint8_t *data, uint32_t dataLength,
                          char *text, size_t textLength)
{
    uint32_t sourceIndex;
    size_t destinationIndex;
    bool highByteFirst;

    if ((dataLength < 2) || (textLength == 0)) {
        return;
    }
    destinationIndex = 0;
    if ((data[0] == 0) || (data[0] == 3)) {
        sourceIndex = 1;
        while ((sourceIndex < dataLength) &&
                (destinationIndex + 1 < textLength) &&
                (data[sourceIndex] != 0)) {
            text[destinationIndex++] = (char)data[sourceIndex++];
        }
    } else {
        sourceIndex = 1;
        highByteFirst = data[0] == 2;
        if ((dataLength >= 3) && (data[1] == 0xff) && (data[2] == 0xfe)) {
            sourceIndex = 3;
            highByteFirst = false;
        } else if ((dataLength >= 3) && (data[1] == 0xfe) &&
                   (data[2] == 0xff)) {
            sourceIndex = 3;
            highByteFirst = true;
        }
        while ((sourceIndex + 1 < dataLength) &&
                (destinationIndex + 1 < textLength)) {
            uint8_t character;

            character = highByteFirst ? data[sourceIndex + 1] :
                        data[sourceIndex];
            if (character == 0) {
                break;
            }
            text[destinationIndex++] = (char)character;
            sourceIndex += 2;
        }
    }
    text[destinationIndex] = '\0';
}

static void FreeTrackList(void)
{
    SRAM_FREE(g_trackNodes);
    EXT_FREE(g_trackText);
    g_trackNodes = NULL;
    g_trackText = NULL;
    g_trackCount = 0;
}

static void LockMusic(void)
{
    if (g_musicMutex != NULL) {
        osMutexAcquire(g_musicMutex, osWaitForever);
    }
}

static void UnlockMusic(void)
{
    if (g_musicMutex != NULL) {
        osMutexRelease(g_musicMutex);
    }
}
