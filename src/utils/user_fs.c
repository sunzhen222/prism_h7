
#include "user_fs.h"
#include "cmsis_os2.h"
#include "stdio.h"
#include "md5.h"
#include "string.h"
#include "drv_sd.h"
#include "user_memory.h"

#define FS_MKFS_WORKBUF_SIZE 4096U

typedef enum {
    FS_OWNER_UNAVAILABLE = 0,
    FS_OWNER_MCU,
    FS_OWNER_TRANSITION,
    FS_OWNER_MSC,
} FsOwner_t;

static FATFS g_spiFlashFs;
static FATFS g_sdFs;
static bool g_sdMounted;
static osMutexId_t g_fsAccessMutex;
static volatile FsOwner_t g_fsOwner = FS_OWNER_UNAVAILABLE;

static bool FsUsesInternalStorage(const char *path);

void FsMount(void)
{
    const osMutexAttr_t mutexAttributes = {
        .name = "fs access",
        .attr_bits = osMutexRecursive,
    };
    FRESULT res;
    uint8_t *mkfsWorkBuf = NULL;
    MKFS_PARM mkfsOpt = {0};

    g_fsAccessMutex = osMutexNew(&mutexAttributes);
    if (g_fsAccessMutex == NULL) {
        printf("filesystem access mutex create failed\n");
        return;
    }

    res = f_mount(&g_spiFlashFs, "0:", 1);
    if (res == FR_NO_FILESYSTEM) {
        printf("f_mount no filesystem, auto format...\n");
        mkfsWorkBuf = SRAM_MALLOC(FS_MKFS_WORKBUF_SIZE);

        // Use SFD (no MBR partition table) so the full SPI flash range is usable.
        mkfsOpt.fmt = FM_ANY | FM_SFD;
        mkfsOpt.n_fat = 0;
        mkfsOpt.align = 0;
        mkfsOpt.n_root = 0;
        mkfsOpt.au_size = 0;

        res = f_mkfs("0:", &mkfsOpt, mkfsWorkBuf, FS_MKFS_WORKBUF_SIZE);
        if (res != FR_OK) {
            printf("f_mkfs err=%d\n", res);
            SRAM_FREE(mkfsWorkBuf);
            return;
        }
        SRAM_FREE(mkfsWorkBuf);

        res = f_mount(&g_spiFlashFs, "0:", 1);
        if (res != FR_OK) {
            printf("f_mount after mkfs err=%d\n", res);
            return;
        }
        printf("filesystem auto formatted and mounted\n");
        g_fsOwner = FS_OWNER_MCU;
        return;
    }

    if (res != FR_OK) {
        printf("f_mount err=%d\n", res);
        return;
    }
    g_fsOwner = FS_OWNER_MCU;
}

bool FsMscTakeOwnership(void)
{
    FRESULT result;
    osStatus_t lockStatus;

    if (g_fsOwner == FS_OWNER_MSC) {
        return true;
    }
    if ((g_fsOwner != FS_OWNER_MCU) || (g_fsAccessMutex == NULL)) {
        return false;
    }

    g_fsOwner = FS_OWNER_TRANSITION;
    lockStatus = osMutexAcquire(g_fsAccessMutex, osWaitForever);
    if (lockStatus != osOK) {
        g_fsOwner = FS_OWNER_MCU;
        return false;
    }

    result = f_mount(NULL, "0:", 0);
    if (result == FR_OK) {
        g_fsOwner = FS_OWNER_MSC;
    } else {
        g_fsOwner = FS_OWNER_MCU;
    }
    osMutexRelease(g_fsAccessMutex);
    return result == FR_OK;
}

bool FsMcuTakeOwnership(void)
{
    FRESULT result;
    osStatus_t lockStatus;

    if (g_fsOwner == FS_OWNER_MCU) {
        return true;
    }
    if ((g_fsOwner != FS_OWNER_MSC) || (g_fsAccessMutex == NULL)) {
        return false;
    }

    g_fsOwner = FS_OWNER_TRANSITION;
    lockStatus = osMutexAcquire(g_fsAccessMutex, osWaitForever);
    if (lockStatus != osOK) {
        g_fsOwner = FS_OWNER_MSC;
        return false;
    }

    result = f_mount(&g_spiFlashFs, "0:", 1);
    if (result == FR_OK) {
        g_fsOwner = FS_OWNER_MCU;
    } else {
        g_fsOwner = FS_OWNER_MSC;
    }
    osMutexRelease(g_fsAccessMutex);
    return result == FR_OK;
}

bool FsMcuStorageReady(void)
{
    return g_fsOwner == FS_OWNER_MCU;
}

bool FsMcuAccessBegin(void)
{
    osStatus_t lockStatus;

    if ((g_fsOwner != FS_OWNER_MCU) || (g_fsAccessMutex == NULL)) {
        return false;
    }

    lockStatus = osMutexAcquire(g_fsAccessMutex, osWaitForever);
    if (lockStatus != osOK) {
        return false;
    }
    if (g_fsOwner != FS_OWNER_MCU) {
        osMutexRelease(g_fsAccessMutex);
        return false;
    }
    return true;
}

void FsMcuAccessEnd(void)
{
    osMutexRelease(g_fsAccessMutex);
}

bool FsGetFreeSpace(const char *path, uint32_t *freeSpaceBytes)
{
    FATFS *fileSystem;
    DWORD freeClusterCount;
    FRESULT result;
    uint64_t capacity;
    bool internalStorage;
    bool accessReady;

    if ((path == NULL) || (freeSpaceBytes == NULL)) {
        return false;
    }
    internalStorage = FsUsesInternalStorage(path);
    accessReady = true;
    if (internalStorage) {
        accessReady = FsMcuAccessBegin();
    }
    if (!accessReady) {
        return false;
    }

    result = f_getfree(path, &freeClusterCount, &fileSystem);
    capacity = 0;
    if (result == FR_OK) {
#if FF_MAX_SS == FF_MIN_SS
        capacity = (uint64_t)freeClusterCount * fileSystem->csize * FF_MAX_SS;
#else
        capacity = (uint64_t)freeClusterCount * fileSystem->csize * fileSystem->ssize;
#endif
    }
    if (internalStorage) {
        FsMcuAccessEnd();
    }
    if (result != FR_OK) {
        return false;
    }
    if (capacity > UINT32_MAX) {
        capacity = UINT32_MAX;
    }
    *freeSpaceBytes = (uint32_t)capacity;
    return true;
}

bool FsSdMount(void)
{
    FRESULT res;

    if (!SdIsReady()) {
        g_sdMounted = false;
        return false;
    }

    res = f_mount(&g_sdFs, "1:", 1);
    if (res != FR_OK) {
        g_sdMounted = false;
        printf("sd filesystem mount failed, error=%u\n", (unsigned int)res);
        return false;
    }

    g_sdMounted = true;
    printf("sd filesystem mounted\n");
    return true;
}

void FsSdUnmount(void)
{
    FRESULT res = f_mount(NULL, "1:", 0);

    g_sdMounted = false;
    if (res == FR_OK) {
        printf("sd filesystem unmounted\n");
    } else {
        printf("sd filesystem unmount failed, error=%u\n", (unsigned int)res);
    }
}

bool FsSdIsMounted(void)
{
    return g_sdMounted && SdIsReady();
}

bool FsSdListRoot(void)
{
    DIR dir;
    FILINFO fileInfo;
    FRESULT res;
    uint32_t entryCount = 0U;

    if (!FsSdIsMounted()) {
        printf("sd ls failed: filesystem not mounted\n");
        return false;
    }

    res = f_opendir(&dir, "1:/");
    if (res != FR_OK) {
        printf("sd ls failed, error=%u\n", (unsigned int)res);
        return false;
    }

    printf("sd root directory:\n");
    for (;;) {
        res = f_readdir(&dir, &fileInfo);
        if ((res != FR_OK) || (fileInfo.fname[0] == '\0')) {
            break;
        }

        if ((fileInfo.fattrib & AM_DIR) != 0U) {
            printf("  dir  %s/\n", fileInfo.fname);
        } else {
            printf("  file %-32s %lu bytes\n", fileInfo.fname,
                   (unsigned long)fileInfo.fsize);
        }
        entryCount++;
    }

    (void)f_closedir(&dir);
    if (res != FR_OK) {
        printf("sd ls failed while reading, error=%u\n", (unsigned int)res);
        return false;
    }

    printf("sd root entries=%lu\n", (unsigned long)entryCount);
    return true;
}


int32_t FsFileLoad(const char *path, uint32_t offset, void *data, uint32_t size)
{
    FIL file;
    UINT readBytes = 0;
    FRESULT res;

    res = f_open(&file, path, FA_READ);
    if (res != FR_OK) {
        return -res;
    }

    if (offset >= f_size(&file)) {
        f_close(&file);
        return -res;
    }

    res = f_lseek(&file, offset);
    if (res != FR_OK) {
        f_close(&file);
        return -res;
    }

    res = f_read(&file, data, size, &readBytes);
    if (res != FR_OK) {
        return -res;
    }

    f_close(&file);

    return (int32_t)readBytes;
}


int32_t FsFileSave(const char *path, const void *data, uint32_t size)
{
    FIL file;
    UINT writtenBytes = 0;
    FRESULT res;
    bool internalStorage;
    bool accessReady = true;

    internalStorage = FsUsesInternalStorage(path);
    if (internalStorage) {
        accessReady = FsMcuAccessBegin();
    }
    if (!accessReady) {
        return -FR_NOT_ENABLED;
    }

    res = f_open(&file, path, FA_CREATE_ALWAYS | FA_WRITE);
    if (res != FR_OK) {
        if (internalStorage) {
            FsMcuAccessEnd();
        }
        return -res;
    }

    res = f_write(&file, data, size, &writtenBytes);
    if (res != FR_OK) {
        f_close(&file);
        if (internalStorage) {
            FsMcuAccessEnd();
        }
        return -res;
    }

    f_close(&file);
    if (internalStorage) {
        FsMcuAccessEnd();
    }

    return (int32_t)writtenBytes;
}


int32_t FsFileAppend(const char *path, const void *data, uint32_t size)
{
    FIL file;
    UINT writtenBytes = 0;
    FRESULT res;
    bool internalStorage;
    bool accessReady = true;

    internalStorage = FsUsesInternalStorage(path);
    if (internalStorage) {
        accessReady = FsMcuAccessBegin();
    }
    if (!accessReady) {
        return -FR_NOT_ENABLED;
    }

    res = f_open(&file, path, FA_OPEN_ALWAYS | FA_WRITE);
    if (res != FR_OK) {
        if (internalStorage) {
            FsMcuAccessEnd();
        }
        return -res;
    }

    res = f_lseek(&file, f_size(&file));
    if (res != FR_OK) {
        f_close(&file);
        if (internalStorage) {
            FsMcuAccessEnd();
        }
        return -res;
    }

    res = f_write(&file, data, size, &writtenBytes);
    if (res != FR_OK) {
        f_close(&file);
        if (internalStorage) {
            FsMcuAccessEnd();
        }
        return -res;
    }

    f_close(&file);
    if (internalStorage) {
        FsMcuAccessEnd();
    }

    return (int32_t)writtenBytes;
}

static bool FsUsesInternalStorage(const char *path)
{
    return (path != NULL) && (path[0] == '0') && (path[1] == ':');
}


int32_t FsFileMd5(uint8_t *result, const char *path)
{
    FIL fp;
    MD5_CTX ctx;
    uint32_t fileSize = 5000;
    uint32_t readBytes = 0;
    int len, changePercent = 0, percent;
    uint8_t fileBuf[256];
    FRESULT res;
    res = f_open(&fp, path, FA_OPEN_EXISTING | FA_READ);
    if (res) {
        FatfsError(res);
        return -res;
    }
    fileSize = f_size(&fp);
    int lastLen = fileSize;
    len = lastLen > 256 ? 256 : lastLen;
    printf("file size=%ld, please wait.\n", fileSize);
    MD5_Init(&ctx);
    while (lastLen) {
        len = lastLen > 256 ? 256  : lastLen;
        res = f_read(&fp, (void*)fileBuf, len, (UINT *)&readBytes);
        if (res) {
            FatfsError(res);
            f_close(&fp);
            return -res;
        }
        lastLen -= len;
        MD5_Update(&ctx, fileBuf, len);
        percent = (fileSize - lastLen) * 100 / fileSize;
        //printf("lastLen=%d,fileSize=%d\n", lastLen, fileSize);
        if (percent != changePercent) {
            changePercent = percent;
            printf("md5 calc percent = %ld\n", (fileSize - lastLen) * 100 / fileSize);
        }
    }
    MD5_Final(result, &ctx);
    f_close(&fp);

    return 0;
}

int32_t FsFileSize(const char *path)
{
    FIL file;
    FRESULT res;

    res = f_open(&file, path, FA_READ);
    if (res == FR_OK) {
        FSIZE_t size = f_size(&file);
        f_close(&file);
        return size;
    } else {
        return -res;
    }
}

static int HasSuffix(const char *name, const char *suffix)
{
    size_t nameLen = strlen(name);
    size_t suffixLen = strlen(suffix);
    if (nameLen < suffixLen) {
        return 0;
    }
    return (strcmp(name + nameLen - suffixLen, suffix) == 0);
}

int32_t FindSuffixFiles(const char *path, const char *suffix, char fileList[][FF_LFN_BUF + 10], uint32_t *fileCount, uint32_t maxFiles)
{
    DIR dir;
    FILINFO fno;
    FRESULT res;
    uint32_t count = 0;

    res = f_opendir(&dir, path);
    if (res != FR_OK) {
        return -res;
    }

    while (1) {
        res = f_readdir(&dir, &fno);
        if (res != FR_OK || fno.fname[0] == 0) {
            break;  // Error or end of directory
        }
        if (fno.fattrib & AM_DIR) {
            continue;  // Skip directories
        }
        if (HasSuffix(fno.fname, suffix)) {
            if (count < maxFiles) {
                if (strlen(path) == 2 && path[1] == ':') {
                    // Root directory case
                    snprintf(fileList[count], FF_LFN_BUF + 10, "%s%s", path, fno.fname);
                } else {
                    snprintf(fileList[count], FF_LFN_BUF + 10, "%s/%s", path, fno.fname);
                }
                count++;
            } else {
                break;  // Reached max files
            }
        }
    }

    f_closedir(&dir);
    *fileCount = count;
    return 0;
}

void FatfsError(FRESULT errNum)
{
    const char *str =
        "OK\0" "DISK_ERR\0" "INT_ERR\0" "NOT_READY\0" "NO_FILE\0" "NO_PATH\0"
        "INVALID_NAME\0" "DENIED\0" "EXIST\0" "INVALID_OBJECT\0" "WRITE_PROTECTED\0"
        "INVALID_DRIVE\0" "NOT_ENABLED\0" "NO_FILE_SYSTEM\0" "MKFS_ABORTED\0" "TIMEOUT\0"
        "LOCKED\0" "NOT_ENOUGH_CORE\0" "TOO_MANY_OPEN_FILES\0" "INVALID_PARAMETER\0";
    FRESULT i;

    for (i = FR_OK; i != errNum && *str; i++) {
        while (*str++) ;
    }
    printf("errNum = %u FR_%s\n", (UINT)errNum, str);
}


