#include "sd_card.h"

#include <stdbool.h>
#include <stdio.h>

#include "drv_sd.h"
#include "user_fs.h"

static void SdCardMount(void);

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

    mounted = FsSdIsMounted();
    if (mounted) {
        FsSdUnmount();
    }
    SdCardDeinit();
    printf("sd card removed\n");
}

static void SdCardMount(void)
{
    bool initialized;

    initialized = SdCardInitialize();
    if (!initialized) {
        printf("sd card init failed\n");
        return;
    }
    FsSdMount();
}
