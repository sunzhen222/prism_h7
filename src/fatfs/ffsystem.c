#include "ff.h"

#if FF_USE_LFN == 3

#include "user_memory.h"

void *ff_memalloc(UINT msize)
{
    return SRAM_MALLOC(msize);
}

void ff_memfree(void *mblock)
{
    SRAM_FREE(mblock);
}

#endif

#if FF_FS_REENTRANT

#include "cmsis_os2.h"

static osMutexId_t g_fatfsMutexes[FF_VOLUMES + 1U];

int ff_mutex_create(int vol)
{
    if ((vol < 0) || (vol > FF_VOLUMES)) {
        return 0;
    }

    g_fatfsMutexes[vol] = osMutexNew(NULL);
    return g_fatfsMutexes[vol] != NULL;
}

void ff_mutex_delete(int vol)
{
    if ((vol >= 0) && (vol <= FF_VOLUMES) &&
            (g_fatfsMutexes[vol] != NULL)) {
        osMutexDelete(g_fatfsMutexes[vol]);
        g_fatfsMutexes[vol] = NULL;
    }
}

int ff_mutex_take(int vol)
{
    if ((vol < 0) || (vol > FF_VOLUMES) ||
            (g_fatfsMutexes[vol] == NULL)) {
        return 0;
    }

    return osMutexAcquire(g_fatfsMutexes[vol], FF_FS_TIMEOUT) == osOK;
}

void ff_mutex_give(int vol)
{
    if ((vol >= 0) && (vol <= FF_VOLUMES) &&
            (g_fatfsMutexes[vol] != NULL)) {
        osMutexRelease(g_fatfsMutexes[vol]);
    }
}

#endif
