#include "play_music.h"

#include <stdio.h>
#include <string.h>

#include "cmsis_os2.h"
#include "ff.h"
#include "audio_task.h"
#include "user_assert.h"
#include "user_fs.h"
#include "user_memory.h"
#include "ui_font.h"

#define PLAY_MUSIC_MAX_TRACKS     32
#define PLAY_MUSIC_SCAN_DEPTH     8
#define PLAY_MUSIC_SD_ROOT        "1:"
#define PLAY_MUSIC_TEXT_STRIDE    (PLAY_MUSIC_PATH_LENGTH + \
                                   PLAY_MUSIC_TITLE_LENGTH + \
                                   PLAY_MUSIC_ARTIST_LENGTH + \
                                   PLAY_MUSIC_ALBUM_LENGTH)
#define PLAY_MUSIC_DEFAULT_VOLUME 70
#define MP3_HEADER_SEARCH_SIZE     4096
#define MP3_HEADER_SEARCH_LIMIT    (64 * 1024)
#define MP3_HEADER_SEARCH_STEP     (MP3_HEADER_SEARCH_SIZE / 2)
#define MP3_CBR_SAMPLE_COUNT       5
#define ID3V1_TAG_SIZE             128

typedef struct {
    uint32_t bitrateKbps;
    uint32_t sampleRate;
    uint16_t frameSize;
    uint16_t samplesPerFrame;
    uint8_t version;
    uint8_t layer;
    bool mono;
    bool crcPresent;
} Mp3FrameHeader_t;

typedef struct PlayMusicNode {
    struct PlayMusicNode *next;
    char *path;
    char *title;
    char *artist;
    char *album;
    uint32_t durationSeconds;
    uint32_t audioOffset;
    uint32_t audioSize;
    uint32_t trackNumber;
    uint32_t folderOrder;
} PlayMusicNode_t;

static bool ScanDirectory(const char *path, uint32_t depth,
                          char paths[][PLAY_MUSIC_PATH_LENGTH],
                          uint32_t *trackCount);
static bool IsMp3File(const char *name);
static bool JoinPath(char *destination, size_t destinationSize,
                     const char *directory, const char *name);
static void CopyText(char *destination, size_t destinationSize,
                     const char *source);
static const char *GetFileName(const char *path);
static void RemoveMp3Extension(char *fileName);
static PlayMusicNode_t *GetTrackNode(uint32_t index);
static void CopyTrack(const PlayMusicNode_t *node, PlayMusicTrack_t *track);
static void SetTrackFallback(PlayMusicNode_t *node);
static void ReadTrackMetadata(PlayMusicNode_t *node);
static uint32_t ParseTrackNumber(const char *text);
static bool IsSameDirectory(const char *firstPath, const char *secondPath);
static bool TrackComesBefore(const PlayMusicNode_t *first, const PlayMusicNode_t *second);
static void SortTracks(PlayMusicNode_t *nodes, uint32_t trackCount);
static void ReadTrackDuration(FIL *file, FSIZE_t audioOffset,
                              PlayMusicNode_t *node);
static bool FindMp3FrameHeader(const uint8_t *data, uint32_t dataLength,
                               uint32_t *frameOffset,
                               Mp3FrameHeader_t *header);
static uint32_t GetMp3AudioSize(FIL *file, FSIZE_t audioOffset);
static bool IsMp3LikelyCbr(FIL *file, FSIZE_t audioOffset,
                           uint32_t audioSize,
                           const Mp3FrameHeader_t *referenceHeader,
                           uint8_t *data, uint32_t dataCapacity);
static bool ReadMp3SampleBitrate(FIL *file, FSIZE_t sampleOffset,
                                 const Mp3FrameHeader_t *referenceHeader,
                                 uint8_t *data, uint32_t dataCapacity);
static bool ParseMp3FrameHeader(const uint8_t *data,
                                Mp3FrameHeader_t *header);
static uint32_t ReadMp3VbrFrameCount(const uint8_t *data,
                                     uint32_t dataLength,
                                     uint32_t frameOffset,
                                     const Mp3FrameHeader_t *header);
static uint32_t ScanMp3Duration(FIL *file, FSIZE_t audioOffset,
                                uint8_t *data, uint32_t dataCapacity);
static uint32_t DecodeSyncSafe(const uint8_t *bytes);
static uint32_t DecodeBigEndian(const uint8_t *bytes);
static bool AppendUtf8Codepoint(char *text, size_t textLength,
                                size_t *textIndex, uint32_t codepoint);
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
static uint32_t g_playStartSeconds;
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
        SortTracks(nodes, trackCount);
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
    LockMusic();
    g_musicState = PLAY_MUSIC_STOPPED;
    UnlockMusic();
    AudioTaskStopAndWait(osWaitForever);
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

    sent = AudioTaskPlay(path);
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
        AudioTaskPause();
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
        AudioTaskResume();
    }
    UnlockMusic();
}

void PlayMusicStop(void)
{
    LockMusic();
    g_musicState = PLAY_MUSIC_STOPPED;
    g_playStartSeconds = 0;
    UnlockMusic();
    AudioTaskStop();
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
    uint32_t elapsedSeconds;
    uint32_t tick;

    tick = osKernelGetTickCount();
    LockMusic();
    if (g_musicState == PLAY_MUSIC_PAUSED) {
        tick = g_pausedTick;
    }
    if (g_musicState == PLAY_MUSIC_STOPPED) {
        elapsedTicks = 0;
        elapsedSeconds = 0;
    } else {
        elapsedTicks = tick - g_playStartTick - g_pausedDuration;
        elapsedSeconds = g_playStartSeconds + elapsedTicks / 1000;
    }
    UnlockMusic();
    return elapsedSeconds;
}

bool PlayMusicSeek(uint32_t elapsedSeconds)
{
    PlayMusicNode_t *node;
    char path[PLAY_MUSIC_PATH_LENGTH];
    uint32_t durationSeconds;
    uint32_t fileOffset;
    bool sent;

    LockMusic();
    node = GetTrackNode(g_currentTrack);
    if ((node == NULL) || (node->durationSeconds == 0)) {
        UnlockMusic();
        return false;
    }
    durationSeconds = node->durationSeconds;
    if (elapsedSeconds >= durationSeconds) {
        elapsedSeconds = durationSeconds - 1;
    }
    fileOffset = node->audioOffset +
                 (uint32_t)(((uint64_t)node->audioSize * elapsedSeconds) /
                            durationSeconds);
    CopyText(path, sizeof(path), node->path);
    UnlockMusic();

    sent = AudioTaskPlayFrom(path, elapsedSeconds, fileOffset);
    return sent;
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

void PlayMusicPlaybackStarted(const char *path, uint32_t elapsedSeconds)
{
    uint32_t tick;

    (void)path;
    tick = osKernelGetTickCount();
    LockMusic();
    g_playStartTick = tick;
    g_playStartSeconds = elapsedSeconds;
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
    playNext = completed &&
               (g_musicState == PLAY_MUSIC_PLAYING) &&
               (g_trackCount > 0);
    g_musicState = PLAY_MUSIC_STOPPED;
    g_playStartSeconds = 0;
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
    const char *fileName;

    fileName = GetFileName(node->path);
    CopyText(track->path, sizeof(track->path), node->path);
    CopyText(track->title, sizeof(track->title), node->title);
    CopyText(track->fileName, sizeof(track->fileName), fileName);
    RemoveMp3Extension(track->fileName);
    CopyText(track->artist, sizeof(track->artist), node->artist);
    CopyText(track->album, sizeof(track->album), node->album);
    track->durationSeconds = node->durationSeconds;
}

static const char *GetFileName(const char *path)
{
    const char *fileName;
    size_t index;

    fileName = path;
    index = 0;
    while (path[index] != '\0') {
        if (path[index] == '/') {
            fileName = &path[index + 1];
        }
        index++;
    }
    return fileName;
}

static void RemoveMp3Extension(char *fileName)
{
    size_t length;
    bool mp3Extension;

    mp3Extension = IsMp3File(fileName);
    if (mp3Extension) {
        length = strlen(fileName);
        fileName[length - 4] = '\0';
    }
}

static void SetTrackFallback(PlayMusicNode_t *node)
{
    const char *fileName;

    fileName = GetFileName(node->path);
    CopyText(node->title, PLAY_MUSIC_TITLE_LENGTH, fileName);
    RemoveMp3Extension(node->title);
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
    char trackText[16];
    uint32_t tagSize;
    uint32_t offset;
    uint8_t version;
    uint8_t tagFlags;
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
        ReadTrackDuration(&file, 0, node);
        f_close(&file);
        return;
    }

    version = header[3];
    tagFlags = header[5];
    tagSize = DecodeSyncSafe(&header[6]);
    offset = 10;
    while ((offset + 10 <= tagSize + 10) && (offset < 65536)) {
        uint32_t frameSize;
        char *destination;
        size_t destinationLength;
        bool titleFrame;
        bool artistFrame;
        bool albumFrame;
        bool trackFrame;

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
        trackFrame = memcmp(header, "TRCK", 4) == 0;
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
        } else if (trackFrame) {
            destination = trackText;
            destinationLength = sizeof(trackText);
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
                if (trackFrame) {
                    node->trackNumber = ParseTrackNumber(trackText);
                }
            }
        }
        offset += 10 + frameSize;
    }
    offset = tagSize + 10;
    if ((tagFlags & 0x10) != 0) {
        offset += 10;
    }
    ReadTrackDuration(&file, offset, node);
    f_close(&file);
}

static uint32_t ParseTrackNumber(const char *text)
{
    uint32_t trackNumber;
    uint32_t digit;

    trackNumber = 0;
    while ((*text == ' ') || (*text == '\t')) {
        text++;
    }
    while ((*text >= '0') && (*text <= '9')) {
        digit = (uint32_t)(*text - '0');
        if (trackNumber > (UINT32_MAX - digit) / 10) {
            return 0;
        }
        trackNumber = trackNumber * 10 + digit;
        text++;
    }
    return trackNumber;
}

static bool IsSameDirectory(const char *firstPath, const char *secondPath)
{
    const char *firstSeparator;
    const char *secondSeparator;
    size_t firstLength;
    size_t secondLength;

    firstSeparator = strrchr(firstPath, '/');
    secondSeparator = strrchr(secondPath, '/');
    firstLength = firstSeparator == NULL ? 0 :
                  (size_t)(firstSeparator - firstPath);
    secondLength = secondSeparator == NULL ? 0 :
                   (size_t)(secondSeparator - secondPath);
    if (firstLength != secondLength) {
        return false;
    }
    return memcmp(firstPath, secondPath, firstLength) == 0;
}

static bool TrackComesBefore(const PlayMusicNode_t *first, const PlayMusicNode_t *second)
{
    if (first->folderOrder != second->folderOrder) {
        return first->folderOrder < second->folderOrder;
    }
    if (first->trackNumber == 0) {
        return false;
    }
    if (second->trackNumber == 0) {
        return true;
    }
    return first->trackNumber < second->trackNumber;
}

static void SortTracks(PlayMusicNode_t *nodes, uint32_t trackCount)
{
    PlayMusicNode_t node;
    uint32_t index;
    uint32_t previousIndex;
    uint32_t insertIndex;
    bool sameDirectory;
    bool comesBefore;

    for (index = 0; index < trackCount; index++) {
        nodes[index].folderOrder = index;
        for (previousIndex = 0; previousIndex < index; previousIndex++) {
            sameDirectory = IsSameDirectory(nodes[previousIndex].path,
                                            nodes[index].path);
            if (sameDirectory) {
                nodes[index].folderOrder = nodes[previousIndex].folderOrder;
                break;
            }
        }
    }

    for (index = 1; index < trackCount; index++) {
        node = nodes[index];
        insertIndex = index;
        while (insertIndex > 0) {
            comesBefore = TrackComesBefore(&node, &nodes[insertIndex - 1]);
            if (!comesBefore) {
                break;
            }
            nodes[insertIndex] = nodes[insertIndex - 1];
            insertIndex--;
        }
        nodes[insertIndex] = node;
    }

    for (index = 0; index < trackCount; index++) {
        nodes[index].next = index + 1 < trackCount ? &nodes[index + 1] : NULL;
    }
}

static void ReadTrackDuration(FIL *file, FSIZE_t audioOffset,
                              PlayMusicNode_t *node)
{
    uint8_t data[MP3_HEADER_SEARCH_SIZE];
    Mp3FrameHeader_t header;
    FRESULT fileResult;
    UINT readBytes;
    FSIZE_t searchOffset;
    uint32_t frameOffset;
    uint32_t frameCount;
    uint32_t searchedBytes;
    uint64_t durationNumerator;
    uint64_t bitrateBitsPerSecond;
    bool cbrFile;
    bool headerFound;

    headerFound = false;
    searchedBytes = 0;
    searchOffset = audioOffset;
    while (searchedBytes < MP3_HEADER_SEARCH_LIMIT) {
        fileResult = f_lseek(file, searchOffset);
        if (fileResult != FR_OK) {
            return;
        }
        fileResult = f_read(file, data, sizeof(data), &readBytes);
        if ((fileResult != FR_OK) || (readBytes < 4)) {
            return;
        }
        headerFound = FindMp3FrameHeader(data, readBytes, &frameOffset,
                                         &header);
        if (headerFound) {
            break;
        }
        if (readBytes < sizeof(data)) {
            return;
        }
        searchOffset += MP3_HEADER_SEARCH_STEP;
        searchedBytes += MP3_HEADER_SEARCH_STEP;
    }
    if (!headerFound) {
        return;
    }

    audioOffset = searchOffset + frameOffset;
    node->audioOffset = (uint32_t)audioOffset;
    node->audioSize = GetMp3AudioSize(file, audioOffset);

    frameCount = ReadMp3VbrFrameCount(data, readBytes, frameOffset, &header);
    if (frameCount > 0) {
        durationNumerator = (uint64_t)frameCount * header.samplesPerFrame;
        node->durationSeconds = (uint32_t)(durationNumerator /
                                           header.sampleRate);
        return;
    }

    cbrFile = IsMp3LikelyCbr(file, audioOffset, node->audioSize, &header,
                             data, sizeof(data));
    if (cbrFile) {
        bitrateBitsPerSecond = (uint64_t)header.bitrateKbps * 1000;
        durationNumerator = (uint64_t)node->audioSize * 8;
        node->durationSeconds = (uint32_t)(durationNumerator /
                                           bitrateBitsPerSecond);
        return;
    }

    node->durationSeconds = ScanMp3Duration(file, audioOffset, data,
                                            sizeof(data));
}

static bool FindMp3FrameHeader(const uint8_t *data, uint32_t dataLength,
                               uint32_t *frameOffset,
                               Mp3FrameHeader_t *header)
{
    Mp3FrameHeader_t nextHeader;
    uint32_t offset;
    bool headerFound;
    bool nextHeaderFound;

    offset = 0;
    while (offset + 4 <= dataLength) {
        headerFound = ParseMp3FrameHeader(&data[offset], header);
        if (headerFound &&
                (offset + header->frameSize + 4 <= dataLength)) {
            nextHeaderFound = ParseMp3FrameHeader(
                                  &data[offset + header->frameSize],
                                  &nextHeader);
            headerFound = nextHeaderFound &&
                          (nextHeader.version == header->version) &&
                          (nextHeader.layer == header->layer) &&
                          (nextHeader.sampleRate == header->sampleRate);
            if (headerFound) {
                *frameOffset = offset;
                return true;
            }
        }
        offset++;
    }
    return false;
}

static uint32_t GetMp3AudioSize(FIL *file, FSIZE_t audioOffset)
{
    uint8_t tagHeader[3] = {0};
    FSIZE_t fileSize;
    FRESULT fileResult;
    UINT readBytes;
    uint32_t audioSize;
    int tagCompare;
    bool id3v1Tag;

    fileSize = f_size(file);
    if (audioOffset >= fileSize) {
        return 0;
    }
    audioSize = (uint32_t)(fileSize - audioOffset);
    if (audioSize < ID3V1_TAG_SIZE) {
        return audioSize;
    }

    fileResult = f_lseek(file, fileSize - ID3V1_TAG_SIZE);
    if (fileResult != FR_OK) {
        return audioSize;
    }
    fileResult = f_read(file, tagHeader, sizeof(tagHeader), &readBytes);
    tagCompare = memcmp(tagHeader, "TAG", sizeof(tagHeader));
    id3v1Tag = (fileResult == FR_OK) &&
               (readBytes == sizeof(tagHeader)) &&
               (tagCompare == 0);
    if (id3v1Tag) {
        audioSize -= ID3V1_TAG_SIZE;
    }
    return audioSize;
}

static bool IsMp3LikelyCbr(FIL *file, FSIZE_t audioOffset,
                           uint32_t audioSize,
                           const Mp3FrameHeader_t *referenceHeader,
                           uint8_t *data, uint32_t dataCapacity)
{
    FSIZE_t lastSampleOffset;
    FSIZE_t sampleOffset;
    uint64_t sampleDistance;
    uint32_t sampleIndex;
    bool bitrateMatched;

    if (audioSize <= MP3_HEADER_SEARCH_SIZE) {
        return false;
    }
    lastSampleOffset = audioOffset + audioSize - MP3_HEADER_SEARCH_SIZE;
    for (sampleIndex = 0; sampleIndex < MP3_CBR_SAMPLE_COUNT;
            sampleIndex++) {
        sampleDistance =
            ((uint64_t)(lastSampleOffset - audioOffset) * sampleIndex) /
            (MP3_CBR_SAMPLE_COUNT - 1);
        sampleOffset = audioOffset + (FSIZE_t)sampleDistance;
        bitrateMatched = ReadMp3SampleBitrate(file, sampleOffset,
                                              referenceHeader, data,
                                              dataCapacity);
        if (!bitrateMatched) {
            return false;
        }
    }
    return true;
}

static bool ReadMp3SampleBitrate(FIL *file, FSIZE_t sampleOffset,
                                 const Mp3FrameHeader_t *referenceHeader,
                                 uint8_t *data, uint32_t dataCapacity)
{
    Mp3FrameHeader_t header;
    Mp3FrameHeader_t nextHeader;
    FRESULT fileResult;
    UINT readBytes;
    uint32_t frameOffset;
    bool headerFound;
    bool nextHeaderFound;

    fileResult = f_lseek(file, sampleOffset);
    if (fileResult != FR_OK) {
        return false;
    }
    fileResult = f_read(file, data, dataCapacity, &readBytes);
    if ((fileResult != FR_OK) || (readBytes < 4)) {
        return false;
    }

    headerFound = FindMp3FrameHeader(data, readBytes, &frameOffset, &header);
    if (!headerFound) {
        return false;
    }
    nextHeaderFound = ParseMp3FrameHeader(
                          &data[frameOffset + header.frameSize], &nextHeader);
    if (!nextHeaderFound) {
        return false;
    }
    return (header.version == referenceHeader->version) &&
           (header.layer == referenceHeader->layer) &&
           (header.sampleRate == referenceHeader->sampleRate) &&
           (header.bitrateKbps == referenceHeader->bitrateKbps) &&
           (nextHeader.bitrateKbps == referenceHeader->bitrateKbps);
}

static bool ParseMp3FrameHeader(const uint8_t *data,
                                Mp3FrameHeader_t *header)
{
    static const uint16_t mpeg1Bitrates[3][15] = {
        {
            0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384,
            416, 448
        },
        {
            0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256,
            320, 384
        },
        {
            0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224,
            256, 320
        },
    };
    static const uint16_t mpeg2Bitrates[3][15] = {
        {
            0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192,
            224, 256
        },
        {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
        {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
    };
    static const uint32_t sampleRates[3] = {44100, 48000, 32000};
    uint32_t bitrateIndex;
    uint32_t sampleRateIndex;
    uint32_t versionBits;
    uint32_t layerBits;
    uint32_t padding;
    uint32_t frameSize;

    if ((data[0] != 0xff) || ((data[1] & 0xe0) != 0xe0)) {
        return false;
    }
    versionBits = (data[1] >> 3) & 0x03;
    layerBits = (data[1] >> 1) & 0x03;
    bitrateIndex = (data[2] >> 4) & 0x0f;
    sampleRateIndex = (data[2] >> 2) & 0x03;
    if ((versionBits == 1) || (layerBits == 0) || (bitrateIndex == 0) ||
            (bitrateIndex == 15) || (sampleRateIndex == 3)) {
        return false;
    }

    header->version = versionBits;
    header->layer = 4 - layerBits;
    header->sampleRate = sampleRates[sampleRateIndex];
    if (versionBits == 2) {
        header->sampleRate /= 2;
    } else if (versionBits == 0) {
        header->sampleRate /= 4;
    }
    if (versionBits == 3) {
        header->bitrateKbps = mpeg1Bitrates[header->layer - 1][bitrateIndex];
    } else {
        header->bitrateKbps = mpeg2Bitrates[header->layer - 1][bitrateIndex];
    }
    if (header->layer == 1) {
        header->samplesPerFrame = 384;
    } else if ((header->layer == 3) && (versionBits != 3)) {
        header->samplesPerFrame = 576;
    } else {
        header->samplesPerFrame = 1152;
    }
    padding = (data[2] >> 1) & 0x01;
    frameSize = header->samplesPerFrame * header->bitrateKbps * 125 /
                header->sampleRate;
    if (header->layer == 1) {
        frameSize &= ~3;
        frameSize += padding * 4;
    } else {
        frameSize += padding;
    }
    header->frameSize = (uint16_t)frameSize;
    header->mono = ((data[3] >> 6) & 0x03) == 3;
    header->crcPresent = (data[1] & 0x01) == 0;
    return frameSize >= 4;
}

static uint32_t ReadMp3VbrFrameCount(const uint8_t *data,
                                     uint32_t dataLength,
                                     uint32_t frameOffset,
                                     const Mp3FrameHeader_t *header)
{
    uint32_t xingOffset;
    uint32_t vbriOffset;
    uint32_t sideInfoSize;
    uint32_t frameEnd;
    uint32_t flags;
    bool xingHeader;
    bool vbriHeader;

    if (header->layer != 3) {
        return 0;
    }
    frameEnd = frameOffset + header->frameSize;
    if (frameEnd > dataLength) {
        frameEnd = dataLength;
    }
    if (header->version == 3) {
        sideInfoSize = header->mono ? 17 : 32;
    } else {
        sideInfoSize = header->mono ? 9 : 17;
    }
    xingOffset = frameOffset + 4 + sideInfoSize;
    if (header->crcPresent) {
        xingOffset += 2;
    }
    if (xingOffset + 12 <= frameEnd) {
        xingHeader = memcmp(&data[xingOffset], "Xing", 4) == 0;
        if (!xingHeader) {
            xingHeader = memcmp(&data[xingOffset], "Info", 4) == 0;
        }
        if (xingHeader) {
            flags = DecodeBigEndian(&data[xingOffset + 4]);
            if ((flags & 0x01) != 0) {
                return DecodeBigEndian(&data[xingOffset + 8]);
            }
        }
    }

    vbriOffset = frameOffset + 36;
    if (vbriOffset + 18 <= frameEnd) {
        vbriHeader = memcmp(&data[vbriOffset], "VBRI", 4) == 0;
        if (vbriHeader) {
            return DecodeBigEndian(&data[vbriOffset + 14]);
        }
    }
    return 0;
}

static uint32_t ScanMp3Duration(FIL *file, FSIZE_t audioOffset,
                                uint8_t *data, uint32_t dataCapacity)
{
    Mp3FrameHeader_t header;
    FRESULT fileResult;
    UINT readBytes;
    uint64_t sampleCount;
    uint32_t sampleRate;
    uint32_t validBytes;
    uint32_t dataOffset;
    uint32_t remainingBytes;
    uint32_t readCapacity;
    bool endOfFile;
    bool headerFound;

    fileResult = f_lseek(file, audioOffset);
    if (fileResult != FR_OK) {
        return 0;
    }
    sampleCount = 0;
    sampleRate = 0;
    validBytes = 0;
    dataOffset = 0;
    endOfFile = false;

    for (;;) {
        remainingBytes = validBytes - dataOffset;
        if (!endOfFile && (remainingBytes < dataCapacity / 2)) {
            if ((remainingBytes > 0) && (dataOffset > 0)) {
                memmove(data, &data[dataOffset], remainingBytes);
            }
            validBytes = remainingBytes;
            dataOffset = 0;
            readCapacity = dataCapacity - validBytes;
            fileResult = f_read(file, &data[validBytes], readCapacity,
                                &readBytes);
            if (fileResult != FR_OK) {
                return 0;
            }
            validBytes += readBytes;
            endOfFile = readBytes < readCapacity;
            remainingBytes = validBytes;
        }
        if (remainingBytes < 4) {
            break;
        }

        headerFound = ParseMp3FrameHeader(&data[dataOffset], &header);
        if (!headerFound || (header.frameSize > remainingBytes)) {
            break;
        }
        if (sampleRate == 0) {
            sampleRate = header.sampleRate;
        } else if (sampleRate != header.sampleRate) {
            break;
        }
        sampleCount += header.samplesPerFrame;
        dataOffset += header.frameSize;
    }
    if (sampleRate == 0) {
        return 0;
    }
    return (uint32_t)(sampleCount / sampleRate);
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

static bool AppendUtf8Codepoint(char *text, size_t textLength,
                                size_t *textIndex, uint32_t codepoint)
{
    uint8_t encoded[4];
    size_t encodedLength;

    if (codepoint <= 0x7f) {
        encoded[0] = (uint8_t)codepoint;
        encodedLength = 1;
    } else if (codepoint <= 0x7ff) {
        encoded[0] = 0xc0 | (uint8_t)(codepoint >> 6);
        encoded[1] = 0x80 | (uint8_t)(codepoint & 0x3f);
        encodedLength = 2;
    } else if (codepoint <= 0xffff) {
        encoded[0] = 0xe0 | (uint8_t)(codepoint >> 12);
        encoded[1] = 0x80 | (uint8_t)((codepoint >> 6) & 0x3f);
        encoded[2] = 0x80 | (uint8_t)(codepoint & 0x3f);
        encodedLength = 3;
    } else if (codepoint <= 0x10ffff) {
        encoded[0] = 0xf0 | (uint8_t)(codepoint >> 18);
        encoded[1] = 0x80 | (uint8_t)((codepoint >> 12) & 0x3f);
        encoded[2] = 0x80 | (uint8_t)((codepoint >> 6) & 0x3f);
        encoded[3] = 0x80 | (uint8_t)(codepoint & 0x3f);
        encodedLength = 4;
    } else {
        return false;
    }
    if (encodedLength >= textLength - *textIndex) {
        return false;
    }
    memcpy(&text[*textIndex], encoded, encodedLength);
    *textIndex += encodedLength;
    return true;
}

static void DecodeId3Text(const uint8_t *data, uint32_t dataLength,
                          char *text, size_t textLength)
{
    uint32_t sourceIndex;
    size_t destinationIndex;
    bool highByteFirst;
    bool appended;

    if (textLength == 0) {
        return;
    }
    text[0] = '\0';
    if (dataLength < 2) {
        return;
    }
    destinationIndex = 0;
    if (data[0] == 3) {
        sourceIndex = 1;
        while ((sourceIndex < dataLength) &&
                (destinationIndex + 1 < textLength) &&
                (data[sourceIndex] != 0)) {
            text[destinationIndex++] = (char)data[sourceIndex++];
        }
    } else if (data[0] == 0) {
        sourceIndex = 1;
        while ((sourceIndex < dataLength) && (data[sourceIndex] != 0)) {
            uint32_t codepoint;
            bool gb2312Found;

            gb2312Found = false;
            codepoint = data[sourceIndex];
            if ((data[sourceIndex] >= 0xa1) &&
                    (sourceIndex + 1 < dataLength)) {
                uint16_t gb2312Code;

                gb2312Code = ((uint16_t)data[sourceIndex] << 8) |
                             data[sourceIndex + 1];
                gb2312Found = UiFontGb2312ToUnicode(gb2312Code,
                                                    &codepoint);
            }
            appended = AppendUtf8Codepoint(text, textLength,
                                           &destinationIndex, codepoint);
            if (!appended) {
                break;
            }
            sourceIndex += gb2312Found ? 2 : 1;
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
        while (sourceIndex + 1 < dataLength) {
            uint16_t codeUnit;
            uint32_t codepoint;

            if (highByteFirst) {
                codeUnit = ((uint16_t)data[sourceIndex] << 8) |
                           data[sourceIndex + 1];
            } else {
                codeUnit = ((uint16_t)data[sourceIndex + 1] << 8) |
                           data[sourceIndex];
            }
            sourceIndex += 2;
            if (codeUnit == 0) {
                break;
            }
            codepoint = codeUnit;
            if ((codeUnit >= 0xd800) && (codeUnit <= 0xdbff) &&
                    (sourceIndex + 1 < dataLength)) {
                uint16_t lowSurrogate;

                if (highByteFirst) {
                    lowSurrogate = ((uint16_t)data[sourceIndex] << 8) |
                                   data[sourceIndex + 1];
                } else {
                    lowSurrogate = ((uint16_t)data[sourceIndex + 1] << 8) |
                                   data[sourceIndex];
                }
                if ((lowSurrogate >= 0xdc00) &&
                        (lowSurrogate <= 0xdfff)) {
                    codepoint = 0x10000 +
                                (((uint32_t)codeUnit - 0xd800) << 10) +
                                ((uint32_t)lowSurrogate - 0xdc00);
                    sourceIndex += 2;
                }
            }
            if ((codepoint >= 0xd800) && (codepoint <= 0xdfff)) {
                codepoint = 0xfffd;
            }
            appended = AppendUtf8Codepoint(text, textLength,
                                           &destinationIndex, codepoint);
            if (!appended) {
                break;
            }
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
