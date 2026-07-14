#include "ff.h"
#include "diskio.h"

#include <stdint.h>

#include "drv_flash.h"
#include "flash_map.h"

#define DEV_QSPI_FLASH 0U

#if FATFS_FLASH_SECTOR_SIZE != FLASH_SECTOR_BYTES
#error "FatFs sector size must match the flash erase sector size"
#endif

#if (FLASH_ADDR_FATFS + FLASH_SIZE_FATFS) > FLASH_SIZE_BYTES
#error "FatFs partition exceeds the external flash capacity"
#endif

static bool DiskRangeValid(LBA_t sector, UINT count);
static uint32_t DiskOffset(LBA_t sector);

DSTATUS disk_status(BYTE pdrv)
{
    return (pdrv == DEV_QSPI_FLASH) ? 0U : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    return disk_status(pdrv);
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    size_t length;

    if ((pdrv != DEV_QSPI_FLASH) || (buff == NULL) ||
            !DiskRangeValid(sector, count)) {
        return RES_PARERR;
    }

    length = (size_t)count * FATFS_FLASH_SECTOR_SIZE;
    return FlashRead(DiskOffset(sector), buff, length) ? RES_OK : RES_ERROR;
}

#if FF_FS_READONLY == 0

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    uint32_t offset;
    size_t length;

    if ((pdrv != DEV_QSPI_FLASH) || (buff == NULL) ||
            !DiskRangeValid(sector, count)) {
        return RES_PARERR;
    }

    offset = DiskOffset(sector);
    for (UINT i = 0U; i < count; i++) {
        if (!FlashEraseSector(offset + (i * FATFS_FLASH_SECTOR_SIZE))) {
            return RES_ERROR;
        }
    }

    length = (size_t)count * FATFS_FLASH_SECTOR_SIZE;
    return FlashProgram(offset, buff, length) ? RES_OK : RES_ERROR;
}

#endif

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    if (pdrv != DEV_QSPI_FLASH) {
        return RES_PARERR;
    }

    switch (cmd) {
    case CTRL_SYNC:
        return RES_OK;

    case GET_SECTOR_COUNT:
        if (buff == NULL) {
            return RES_PARERR;
        }
        *(LBA_t *)buff = FATFS_FLASH_SECTOR_COUNT;
        return RES_OK;

    case GET_SECTOR_SIZE:
        if (buff == NULL) {
            return RES_PARERR;
        }
        *(WORD *)buff = FATFS_FLASH_SECTOR_SIZE;
        return RES_OK;

    case GET_BLOCK_SIZE:
        if (buff == NULL) {
            return RES_PARERR;
        }
        *(DWORD *)buff = 1U;
        return RES_OK;

    default:
        return RES_PARERR;
    }
}

static bool DiskRangeValid(LBA_t sector, UINT count)
{
    return (count != 0U) &&
           (sector < FATFS_FLASH_SECTOR_COUNT) &&
           (count <= (FATFS_FLASH_SECTOR_COUNT - sector));
}

static uint32_t DiskOffset(LBA_t sector)
{
    return FLASH_ADDR_FATFS + ((uint32_t)sector * FATFS_FLASH_SECTOR_SIZE);
}
