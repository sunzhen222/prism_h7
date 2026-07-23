#include "usbd_storage_if.h"

#include <stdbool.h>

#include "ff.h"
#include "diskio.h"
#include "flash_map.h"
#include "usb_task.h"

#define STORAGE_LUN_COUNT 1U
#define STORAGE_DRIVE     0U

static int8_t StorageInit(uint8_t lun);
static int8_t StorageGetCapacity(uint8_t lun, uint32_t *blockCount,
                                 uint16_t *blockSize);
static int8_t StorageIsReady(uint8_t lun);
static int8_t StorageIsWriteProtected(uint8_t lun);
static int8_t StorageRead(uint8_t lun, uint8_t *buffer, uint32_t blockAddress,
                          uint16_t blockCount);
static int8_t StorageWrite(uint8_t lun, uint8_t *buffer, uint32_t blockAddress,
                           uint16_t blockCount);
static int8_t StorageSync(uint8_t lun);
static int8_t StorageGetMaxLun(void);

static bool g_storageDirty;

static const uint8_t g_storageInquiryData[] = {
    0x00U, 0x80U, 0x02U, 0x02U, STANDARD_INQUIRY_DATA_LEN - 5U,
    0x00U, 0x00U, 0x00U,
    'P', 'R', 'I', 'S', 'M', ' ', ' ', ' ',
    'F', 'l', 'a', 's', 'h', ' ', 'D', 'i',
    's', 'k', ' ', ' ', ' ', ' ', ' ', ' ',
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
    StorageGetMaxLun,
    g_storageInquiryData,
};

static int8_t StorageInit(uint8_t lun)
{
    if (lun >= STORAGE_LUN_COUNT) {
        return USBD_FAIL;
    }
    return (disk_initialize(STORAGE_DRIVE) == 0U) ? USBD_OK : USBD_FAIL;
}

static int8_t StorageGetCapacity(uint8_t lun, uint32_t *blockCount,
                                 uint16_t *blockSize)
{
    if ((lun >= STORAGE_LUN_COUNT) || (blockCount == NULL) ||
            (blockSize == NULL)) {
        return USBD_FAIL;
    }

    *blockCount = FATFS_FLASH_SECTOR_COUNT;
    *blockSize = FATFS_FLASH_SECTOR_SIZE;
    return USBD_OK;
}

static int8_t StorageIsReady(uint8_t lun)
{
    if (lun >= STORAGE_LUN_COUNT) {
        return USBD_FAIL;
    }
    return (disk_status(STORAGE_DRIVE) == 0U) ? USBD_OK : USBD_FAIL;
}

static int8_t StorageIsWriteProtected(uint8_t lun)
{
    return (lun < STORAGE_LUN_COUNT) ? USBD_OK : USBD_FAIL;
}

static int8_t StorageRead(uint8_t lun, uint8_t *buffer, uint32_t blockAddress,
                          uint16_t blockCount)
{
    if ((lun >= STORAGE_LUN_COUNT) || (buffer == NULL)) {
        return USBD_FAIL;
    }
    return (disk_read(STORAGE_DRIVE, buffer, blockAddress, blockCount) == RES_OK) ?
           USBD_OK : USBD_FAIL;
}

static int8_t StorageWrite(uint8_t lun, uint8_t *buffer,
                           uint32_t blockAddress, uint16_t blockCount)
{
    DRESULT result;

    if ((lun >= STORAGE_LUN_COUNT) || (buffer == NULL)) {
        return USBD_FAIL;
    }

    UsbMscStorageWriteStarted();
    result = disk_write(STORAGE_DRIVE, buffer, blockAddress, blockCount);
    if (result != RES_OK) {
        return USBD_FAIL;
    }

    g_storageDirty = true;
    UsbMscStorageWriteCompleted();
    return USBD_OK;
}

static int8_t StorageSync(uint8_t lun)
{
    DRESULT result;

    if (lun >= STORAGE_LUN_COUNT) {
        return USBD_FAIL;
    }

    result = disk_ioctl(STORAGE_DRIVE, CTRL_SYNC, NULL);
    if (result != RES_OK) {
        return USBD_FAIL;
    }

    if (g_storageDirty) {
        g_storageDirty = false;
        UsbMscStorageSyncCompleted();
    }
    return USBD_OK;
}

static int8_t StorageGetMaxLun(void)
{
    return STORAGE_LUN_COUNT - 1U;
}
