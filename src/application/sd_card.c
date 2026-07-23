#include "sd_card.h"

#include <stdbool.h>
#include <stdio.h>

#include "drv_sd.h"
#include "play_music.h"
#include "ui_msg.h"
#include "user_fs.h"

#define SD_MUSIC_SCAN_TEXT "Scanning music..."

static bool SdCardMount(void);

void SdCardAppInit(void)
{
    bool inserted;

    inserted = SdIsInserted();
    if (inserted) {
        printf("sd card inserted at startup\n");
        SdCardMount();
    } else {
        printf("sd card removed at startup\n");
    }
}

void SdCardAppInserted(void)
{
    printf("sd card inserted\n");
    SdCardMount();
}

void SdCardAppRemoved(void)
{
    bool mounted;

    PlayMusicClearTracks();
    mounted = FsSdIsMounted();
    if (mounted) {
        FsSdUnmount();
    }
    SdCardDeinit();
    printf("sd card removed\n");
}

static bool SdCardMount(void)
{
    bool initialized;
    bool mounted;

    initialized = SdCardInitialize();
    if (!initialized) {
        printf("sd card init failed\n");
        return false;
    }
    mounted = FsSdMount();
    if (mounted) {
        SendUiMsg(UI_MSG_CODE_LOADING_SHOW, SD_MUSIC_SCAN_TEXT, sizeof(SD_MUSIC_SCAN_TEXT));
        PlayMusicRefreshTracks();
        SendUiMsg(UI_MSG_CODE_LOADING_HIDE, NULL, 0);
    }
    return mounted;
}
