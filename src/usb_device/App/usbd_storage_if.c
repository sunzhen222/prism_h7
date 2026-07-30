#include "usbd_storage_if.h"

#include <stdbool.h>

#include "ff.h"
#include "diskio.h"
#include "drv_sd.h"
#include "flash_map.h"
#include "usb_task.h"

#define STORAGE_LUN_COUNT          2
#define STORAGE_FLASH_LUN          0
#define STORAGE_SD_LUN             1
#define STORAGE_FLASH_DRIVE        0
#define STORAGE_SD_SYNC_TIMEOUT_MS 5000

static int8_t StorageInit(uint8_t lun);
static int8_t StorageGetCapacity(uint8_t lun, uint32_t *blockCount, uint16_t *blockSize);
static int8_t StorageIsReady(uint8_t lun);
static int8_t StorageIsWriteProtected(uint8_t lun);
static int8_t StorageRead(uint8_t lun, uint8_t *buffer, uint32_t blockAddress, uint16_t blockCount);
static int8_t StorageWrite(uint8_t lun, uint8_t *buffer, uint32_t blockAddress, uint16_t blockCount);
static int8_t StorageSync(uint8_t lun);
static int8_t StorageEject(uint8_t lun);
static int8_t StorageGetMaxLun(void);

static bool g_storageDirty;

static const uint8_t g_storageInquiryData[] = {
    0x00U, 0x80U, 0x02U, 0x02U, STANDARD_INQUIRY_DATA_LEN - 5U,
    0x00U, 0x00U, 0x00U,
    'P', 'R', 'I', 'S', 'M', ' ', ' ', ' ',
    'F', 'l', 'a', 's', 'h', ' ', 'D', 'i',
    's', 'k', ' ', ' ', ' ', ' ', ' ', ' ',
    '1', '.', '0', '0',

    0x00, 0x80, 0x02, 0x02, STANDARD_INQUIRY_DATA_LEN - 5,
    0x00, 0x00, 0x00,
    'P', 'R', 'I', 'S', 'M', ' ', ' ', ' ',
    'S', 'D', ' ', 'C', 'a', 'r', 'd', ' ',
    'R', 'e', 'a', 'd', 'e', 'r', ' ', ' ',
    '1', '.', '0', '0',
};

USBD_StorageTypeDef USBD_Storage_Interface_fops_HS = {
    StorageInit,
    StorageGetCapacity,
    StorageIsReady,
    StorageIsWriteProtected,
    StorageRead,
    StorageWrite,
    StorageSync,
    StorageEject,
    StorageGetMaxLun,
    g_storageInquiryData,
};

static int8_t StorageInit(uint8_t lun)
{
    DSTATUS diskStatus;
    bool ownershipReady;
    bool ready;

    if (lun == STORAGE_FLASH_LUN) {
        ownershipReady = UsbMscStorageMounted();
        if (!ownershipReady) {
            return USBD_FAIL;
        }
        diskStatus = disk_initialize(STORAGE_FLASH_DRIVE);
        return (diskStatus == 0) ? USBD_OK : USBD_FAIL;
    }
    if (lun == STORAGE_SD_LUN) {
        ready = SdIsReady();
        return ready ? USBD_OK : USBD_FAIL;
    }
    return USBD_FAIL;
}

static int8_t StorageGetCapacity(uint8_t lun, uint32_t *blockCount, uint16_t *blockSize)
{
    uint32_t sdBlockCount;

    if ((blockCount == NULL) || (blockSize == NULL)) {
        return USBD_FAIL;
    }

    if (lun == STORAGE_FLASH_LUN) {
        *blockCount = FATFS_FLASH_SECTOR_COUNT;
        *blockSize = FATFS_FLASH_SECTOR_SIZE;
        return USBD_OK;
    }
    if (lun == STORAGE_SD_LUN) {
        sdBlockCount = SdBlockCount();
        if (sdBlockCount == 0) {
            return USBD_FAIL;
        }
        *blockCount = sdBlockCount;
        *blockSize = SD_BLOCK_SIZE;
        return USBD_OK;
    }
    return USBD_FAIL;
}

static int8_t StorageIsReady(uint8_t lun)
{
    DSTATUS diskStatus;
    bool ownershipReady;
    bool ready;

    if (lun == STORAGE_FLASH_LUN) {
        ownershipReady = UsbMscStorageActive();
        if (!ownershipReady) {
            return USBD_FAIL;
        }
        diskStatus = disk_status(STORAGE_FLASH_DRIVE);
        return (diskStatus == 0) ? USBD_OK : USBD_FAIL;
    }
    if (lun == STORAGE_SD_LUN) {
        ready = SdIsReady();
        return ready ? USBD_OK : USBD_FAIL;
    }
    return USBD_FAIL;
}

static int8_t StorageIsWriteProtected(uint8_t lun)
{
    return (lun < STORAGE_LUN_COUNT) ? USBD_OK : USBD_FAIL;
}

static int8_t StorageRead(uint8_t lun, uint8_t *buffer, uint32_t blockAddress, uint16_t blockCount)
{
    DRESULT diskResult;
    bool ownershipReady;
    bool readOk;

    if (buffer == NULL) {
        return USBD_FAIL;
    }

    if (lun == STORAGE_FLASH_LUN) {
        ownershipReady = UsbMscStorageActive();
        if (!ownershipReady) {
            return USBD_FAIL;
        }
        diskResult = disk_read(STORAGE_FLASH_DRIVE, buffer, blockAddress, blockCount);
        return (diskResult == RES_OK) ? USBD_OK : USBD_FAIL;
    }
    if (lun == STORAGE_SD_LUN) {
        readOk = SdReadBlocks(buffer, blockAddress, blockCount);
        return readOk ? USBD_OK : USBD_FAIL;
    }
    return USBD_FAIL;
}

static int8_t StorageWrite(uint8_t lun, uint8_t *buffer, uint32_t blockAddress, uint16_t blockCount)
{
    DRESULT diskResult;
    bool ownershipReady;
    bool writeOk;

    if (buffer == NULL) {
        return USBD_FAIL;
    }

    if (lun == STORAGE_FLASH_LUN) {
        ownershipReady = UsbMscStorageActive();
        if (!ownershipReady) {
            return USBD_FAIL;
        }
        UsbMscStorageWriteStarted();
        diskResult = disk_write(STORAGE_FLASH_DRIVE, buffer, blockAddress, blockCount);
        if (diskResult != RES_OK) {
            return USBD_FAIL;
        }
        g_storageDirty = true;
        UsbMscStorageWriteCompleted();
        return USBD_OK;
    }
    if (lun == STORAGE_SD_LUN) {
        writeOk = SdWriteBlocks(buffer, blockAddress, blockCount);
        return writeOk ? USBD_OK : USBD_FAIL;
    }
    return USBD_FAIL;
}

static int8_t StorageSync(uint8_t lun)
{
    DRESULT diskResult;
    bool syncOk;

    if (lun == STORAGE_FLASH_LUN) {
        diskResult = disk_ioctl(STORAGE_FLASH_DRIVE, CTRL_SYNC, NULL);
        if (diskResult != RES_OK) {
            return USBD_FAIL;
        }
        if (g_storageDirty) {
            g_storageDirty = false;
            UsbMscStorageSyncCompleted();
        }
        return USBD_OK;
    }
    if (lun == STORAGE_SD_LUN) {
        syncOk = SdSync(STORAGE_SD_SYNC_TIMEOUT_MS);
        return syncOk ? USBD_OK : USBD_FAIL;
    }
    return USBD_FAIL;
}

static int8_t StorageEject(uint8_t lun)
{
    bool ownershipReady;

    if (lun == STORAGE_FLASH_LUN) {
        ownershipReady = UsbMscStorageEjected();
        return ownershipReady ? USBD_OK : USBD_FAIL;
    }
    if (lun == STORAGE_SD_LUN) {
        return USBD_OK;
    }
    return USBD_FAIL;
}

static int8_t StorageGetMaxLun(void)
{
    return STORAGE_LUN_COUNT - 1;
}
