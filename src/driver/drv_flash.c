#include "drv_flash.h"

#include <stdio.h>
#include <string.h>

#include "cmsis_os2.h"
#include "drv_qspi.h"
#include "drv_rng.h"
#include "stm32h7xx_hal.h"
#include "test_cmd.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_utils.h"

#define FLASH_CMD_WRITE_ENABLE     0x06U
#define FLASH_CMD_READ_STATUS_1    0x05U
#define FLASH_CMD_READ_STATUS_2    0x35U
#define FLASH_CMD_WRITE_STATUS_2   0x31U
#define FLASH_CMD_READ_JEDEC_ID    0x9FU
#define FLASH_CMD_RESET_ENABLE     0x66U
#define FLASH_CMD_RESET            0x99U
#define FLASH_CMD_QUAD_OUTPUT_READ 0x6BU
#define FLASH_CMD_PAGE_PROGRAM     0x02U
#define FLASH_CMD_SECTOR_ERASE     0x20U

#define FLASH_STATUS_1_BUSY        0x01U
#define FLASH_STATUS_2_QUAD_ENABLE 0x02U
#define FLASH_JEDEC_ID_W25Q128JV   0xEF4018U
#define FLASH_TIMEOUT_MS           1000U

static uint32_t g_flashJedecId;

static bool FlashControllerInit(void);
static bool FlashCommand(uint32_t instruction, uint32_t dataMode,
                         uint32_t dataLength);
static bool FlashAddressCommand(uint32_t instruction, uint32_t address,
                                uint32_t dataMode, uint32_t dataLength);
static bool FlashReadRegister(uint32_t instruction, uint8_t *value);
static bool FlashReset(void);
static bool FlashWaitReady(void);
static bool FlashEnableQuadMode(void);
static bool FlashReadId(void);
static bool FlashEnableMemoryMapped(void);
static bool FlashDisableMemoryMapped(void);
static bool FlashLockScheduler(int32_t *lockState);
static void FlashRestoreScheduler(int32_t lockState);
static bool FlashWriteEnable(void);
static bool FlashEraseSectorIndirect(uint32_t offset);
static bool FlashProgramIndirect(uint32_t offset, const uint8_t *data,
                                 size_t length);
static void FlashTestFunc(int argc, char *argv[]);

void FlashInit(void)
{
    ASSERT(FlashControllerInit());
    ASSERT(FlashReset());
    ASSERT(FlashReadId());
    ASSERT(g_flashJedecId == FLASH_JEDEC_ID_W25Q128JV);
    ASSERT(FlashEnableQuadMode());
    ASSERT(FlashEnableMemoryMapped());
    RegisterTestCmd("flash test", FlashTestFunc);
}

bool FlashRead(uint32_t offset, void *data, size_t length)
{
    if ((data == NULL) || (offset > FLASH_SIZE_BYTES) ||
            (length > (FLASH_SIZE_BYTES - offset))) {
        return false;
    }

    memcpy(data, &FLASH_MEMORY[offset], length);
    return true;
}

uint32_t FlashJedecId(void)
{
    return g_flashJedecId;
}

bool FlashEraseSector(uint32_t offset)
{
    int32_t lockState;
    bool schedulerReady;
    bool mappingDisabled;
    bool operationOk;
    bool mappingOk;

    if ((offset >= FLASH_SIZE_BYTES) ||
            ((offset % FLASH_SECTOR_BYTES) != 0)) {
        return false;
    }

    schedulerReady = FlashLockScheduler(&lockState);
    if (!schedulerReady) {
        return false;
    }
    mappingDisabled = FlashDisableMemoryMapped();
    if (!mappingDisabled) {
        FlashRestoreScheduler(lockState);
        return false;
    }

    operationOk = FlashEraseSectorIndirect(offset);
    mappingOk = FlashEnableMemoryMapped();
    FlashRestoreScheduler(lockState);
    return operationOk && mappingOk;
}

bool FlashProgram(uint32_t offset, const void *data, size_t length)
{
    int32_t lockState;
    bool schedulerReady;
    bool mappingDisabled;
    bool operationOk;
    bool mappingOk;

    if (((data == NULL) && (length != 0U)) ||
            (offset > FLASH_SIZE_BYTES) ||
            (length > (FLASH_SIZE_BYTES - offset))) {
        return false;
    }

    schedulerReady = FlashLockScheduler(&lockState);
    if (!schedulerReady) {
        return false;
    }
    mappingDisabled = FlashDisableMemoryMapped();
    if (!mappingDisabled) {
        FlashRestoreScheduler(lockState);
        return false;
    }

    operationOk = FlashProgramIndirect(offset, data, length);
    mappingOk = FlashEnableMemoryMapped();
    FlashRestoreScheduler(lockState);
    return operationOk && mappingOk;
}

static bool FlashControllerInit(void)
{
    const OSPI_InitTypeDef config = {
        .FifoThreshold = 1,
        .DualQuad = HAL_OSPI_DUALQUAD_DISABLE,
        .MemoryType = HAL_OSPI_MEMTYPE_MICRON,
        .DeviceSize = 24,
        .ChipSelectHighTime = 2,
        .FreeRunningClock = HAL_OSPI_FREERUNCLK_DISABLE,
        .ClockMode = HAL_OSPI_CLOCK_MODE_0,
        .WrapSize = HAL_OSPI_WRAP_NOT_SUPPORTED,
        .ClockPrescaler = 1,
        .SampleShifting = HAL_OSPI_SAMPLE_SHIFTING_HALFCYCLE,
        .DelayHoldQuarterCycle = HAL_OSPI_DHQC_DISABLE,
        .ChipSelectBoundary = 0,
        .DelayBlockBypass = HAL_OSPI_DELAY_BLOCK_BYPASSED,
        .MaxTran = 0,
        .Refresh = 0,
    };

    return QspiInit(&hospi1, OCTOSPI1, &config);
}

static bool FlashCommand(uint32_t instruction, uint32_t dataMode,
                         uint32_t dataLength)
{
    OSPI_RegularCmdTypeDef command = {0};

    command.OperationType = HAL_OSPI_OPTYPE_COMMON_CFG;
    command.FlashId = HAL_OSPI_FLASH_ID_1;
    command.Instruction = instruction;
    command.InstructionMode = HAL_OSPI_INSTRUCTION_1_LINE;
    command.InstructionSize = HAL_OSPI_INSTRUCTION_8_BITS;
    command.InstructionDtrMode = HAL_OSPI_INSTRUCTION_DTR_DISABLE;
    command.AddressMode = HAL_OSPI_ADDRESS_NONE;
    command.AlternateBytesMode = HAL_OSPI_ALTERNATE_BYTES_NONE;
    command.DataMode = dataMode;
    command.DataDtrMode = HAL_OSPI_DATA_DTR_DISABLE;
    command.NbData = dataLength;
    command.DQSMode = HAL_OSPI_DQS_DISABLE;
    command.SIOOMode = HAL_OSPI_SIOO_INST_EVERY_CMD;

    return HAL_OSPI_Command(&hospi1, &command, FLASH_TIMEOUT_MS) == HAL_OK;
}

static bool FlashAddressCommand(uint32_t instruction, uint32_t address,
                                uint32_t dataMode, uint32_t dataLength)
{
    OSPI_RegularCmdTypeDef command = {0};

    command.OperationType = HAL_OSPI_OPTYPE_COMMON_CFG;
    command.FlashId = HAL_OSPI_FLASH_ID_1;
    command.Instruction = instruction;
    command.InstructionMode = HAL_OSPI_INSTRUCTION_1_LINE;
    command.InstructionSize = HAL_OSPI_INSTRUCTION_8_BITS;
    command.InstructionDtrMode = HAL_OSPI_INSTRUCTION_DTR_DISABLE;
    command.Address = address;
    command.AddressMode = HAL_OSPI_ADDRESS_1_LINE;
    command.AddressSize = HAL_OSPI_ADDRESS_24_BITS;
    command.AddressDtrMode = HAL_OSPI_ADDRESS_DTR_DISABLE;
    command.AlternateBytesMode = HAL_OSPI_ALTERNATE_BYTES_NONE;
    command.DataMode = dataMode;
    command.DataDtrMode = HAL_OSPI_DATA_DTR_DISABLE;
    command.NbData = dataLength;
    command.DQSMode = HAL_OSPI_DQS_DISABLE;
    command.SIOOMode = HAL_OSPI_SIOO_INST_EVERY_CMD;

    return HAL_OSPI_Command(&hospi1, &command, FLASH_TIMEOUT_MS) == HAL_OK;
}

static bool FlashReadRegister(uint32_t instruction, uint8_t *value)
{
    if (!FlashCommand(instruction, HAL_OSPI_DATA_1_LINE, 1U)) {
        return false;
    }
    return HAL_OSPI_Receive(&hospi1, value, FLASH_TIMEOUT_MS) == HAL_OK;
}

static bool FlashReset(void)
{
    if (!FlashCommand(FLASH_CMD_RESET_ENABLE, HAL_OSPI_DATA_NONE, 0U) ||
            !FlashCommand(FLASH_CMD_RESET, HAL_OSPI_DATA_NONE, 0U)) {
        return false;
    }

    HAL_Delay(1U);
    return FlashWaitReady();
}

static bool FlashWaitReady(void)
{
    uint32_t startTick = HAL_GetTick();
    uint8_t status;

    do {
        if (!FlashReadRegister(FLASH_CMD_READ_STATUS_1, &status)) {
            return false;
        }
        if ((status & FLASH_STATUS_1_BUSY) == 0U) {
            return true;
        }
    } while ((HAL_GetTick() - startTick) < FLASH_TIMEOUT_MS);

    return false;
}

static bool FlashEnableQuadMode(void)
{
    uint8_t status;

    if (!FlashReadRegister(FLASH_CMD_READ_STATUS_2, &status)) {
        return false;
    }
    if ((status & FLASH_STATUS_2_QUAD_ENABLE) != 0U) {
        return true;
    }

    status |= FLASH_STATUS_2_QUAD_ENABLE;
    if (!FlashCommand(FLASH_CMD_WRITE_ENABLE, HAL_OSPI_DATA_NONE, 0U) ||
            !FlashCommand(FLASH_CMD_WRITE_STATUS_2,
                          HAL_OSPI_DATA_1_LINE, 1U) ||
            (HAL_OSPI_Transmit(&hospi1, &status, FLASH_TIMEOUT_MS) != HAL_OK) ||
            !FlashWaitReady()) {
        return false;
    }

    return FlashReadRegister(FLASH_CMD_READ_STATUS_2, &status) &&
           ((status & FLASH_STATUS_2_QUAD_ENABLE) != 0U);
}

static bool FlashReadId(void)
{
    uint8_t id[3];

    if (!FlashCommand(FLASH_CMD_READ_JEDEC_ID,
                      HAL_OSPI_DATA_1_LINE, sizeof(id)) ||
            (HAL_OSPI_Receive(&hospi1, id, FLASH_TIMEOUT_MS) != HAL_OK)) {
        return false;
    }

    g_flashJedecId = ((uint32_t)id[0] << 16U) |
                     ((uint32_t)id[1] << 8U) | id[2];
    return true;
}

static bool FlashEnableMemoryMapped(void)
{
    OSPI_RegularCmdTypeDef command = {0};
    OSPI_MemoryMappedTypeDef memoryMappedConfig = {0};

    command.OperationType = HAL_OSPI_OPTYPE_READ_CFG;
    command.FlashId = HAL_OSPI_FLASH_ID_1;
    command.Instruction = FLASH_CMD_QUAD_OUTPUT_READ;
    command.InstructionMode = HAL_OSPI_INSTRUCTION_1_LINE;
    command.InstructionSize = HAL_OSPI_INSTRUCTION_8_BITS;
    command.InstructionDtrMode = HAL_OSPI_INSTRUCTION_DTR_DISABLE;
    command.AddressMode = HAL_OSPI_ADDRESS_1_LINE;
    command.AddressSize = HAL_OSPI_ADDRESS_24_BITS;
    command.AddressDtrMode = HAL_OSPI_ADDRESS_DTR_DISABLE;
    command.AlternateBytesMode = HAL_OSPI_ALTERNATE_BYTES_NONE;
    command.DataMode = HAL_OSPI_DATA_4_LINES;
    command.DataDtrMode = HAL_OSPI_DATA_DTR_DISABLE;
    command.DummyCycles = 8U;
    command.DQSMode = HAL_OSPI_DQS_DISABLE;
    command.SIOOMode = HAL_OSPI_SIOO_INST_EVERY_CMD;
    if (HAL_OSPI_Command(&hospi1, &command, FLASH_TIMEOUT_MS) != HAL_OK) {
        return false;
    }

    /* HAL requires both mapped command configurations before it can enter
       memory-mapped mode. The MPU prevents applications from using this
       write command. ES0491 2.8.6 requires DQSE even without a DQS pin. */
    command.OperationType = HAL_OSPI_OPTYPE_WRITE_CFG;
    command.Instruction = FLASH_CMD_PAGE_PROGRAM;
    command.DataMode = HAL_OSPI_DATA_1_LINE;
    command.DummyCycles = 0U;
    command.DQSMode = HAL_OSPI_DQS_ENABLE;
    if (HAL_OSPI_Command(&hospi1, &command, FLASH_TIMEOUT_MS) != HAL_OK) {
        return false;
    }

    memoryMappedConfig.TimeOutActivation = HAL_OSPI_TIMEOUT_COUNTER_DISABLE;
    memoryMappedConfig.TimeOutPeriod = 0U;
    return HAL_OSPI_MemoryMapped(&hospi1, &memoryMappedConfig) == HAL_OK;
}

static bool FlashDisableMemoryMapped(void)
{
    return HAL_OSPI_Abort(&hospi1) == HAL_OK;
}

static bool FlashLockScheduler(int32_t *lockState)
{
    int32_t result;
    osKernelState_t kernelState;

    *lockState = -1;
    kernelState = osKernelGetState();
    if (kernelState == osKernelLocked) {
        return true;
    }
    if (kernelState != osKernelRunning) {
        return true;
    }

    result = osKernelLock();
    if (result < 0) {
        return false;
    }
    *lockState = result;
    return true;
}

static void FlashRestoreScheduler(int32_t lockState)
{
    if (lockState >= 0) {
        osKernelRestoreLock(lockState);
    }
}

static bool FlashWriteEnable(void)
{
    uint8_t status;

    return FlashCommand(FLASH_CMD_WRITE_ENABLE, HAL_OSPI_DATA_NONE, 0U) &&
           FlashReadRegister(FLASH_CMD_READ_STATUS_1, &status) &&
           ((status & 0x02U) != 0U);
}

static bool FlashEraseSectorIndirect(uint32_t offset)
{
    return FlashWriteEnable() &&
           FlashAddressCommand(FLASH_CMD_SECTOR_ERASE, offset,
                               HAL_OSPI_DATA_NONE, 0U) &&
           FlashWaitReady();
}

static bool FlashProgramIndirect(uint32_t offset, const uint8_t *data,
                                 size_t length)
{
    while (length != 0U) {
        size_t pageSpace = FLASH_PAGE_BYTES - (offset % FLASH_PAGE_BYTES);
        size_t chunkLength = length < pageSpace ? length : pageSpace;

        if (!FlashWriteEnable() ||
                !FlashAddressCommand(FLASH_CMD_PAGE_PROGRAM, offset,
                                     HAL_OSPI_DATA_1_LINE,
                                     (uint32_t)chunkLength) ||
                (HAL_OSPI_Transmit(&hospi1, (uint8_t *)data,
                                   FLASH_TIMEOUT_MS) != HAL_OK) ||
                !FlashWaitReady()) {
            return false;
        }

        offset += (uint32_t)chunkLength;
        data += chunkLength;
        length -= chunkLength;
    }
    return true;
}

static void FlashTestFunc(int argc, char *argv[])
{
    const uint32_t testOffset = FLASH_SIZE_BYTES - FLASH_SECTOR_BYTES;
    uint8_t *originalData;
    uint8_t *randomData;
    uint8_t *readData;

    (void)argc;
    (void)argv;

    originalData = SRAM_MALLOC(FLASH_SECTOR_BYTES);
    randomData = SRAM_MALLOC(FLASH_SECTOR_BYTES);
    readData = SRAM_MALLOC(FLASH_SECTOR_BYTES);
    ASSERT(originalData != NULL);
    ASSERT(randomData != NULL);
    ASSERT(readData != NULL);

    printf("W25Q128JV JEDEC ID: 0x%06lx\n", (unsigned long)g_flashJedecId);
    printf("FLASH test sector: offset=0x%08lx size=%lu\n",
           (unsigned long)testOffset, (unsigned long)FLASH_SECTOR_BYTES);

    ASSERT(FlashRead(testOffset, originalData, FLASH_SECTOR_BYTES));
    ASSERT(RngFill(randomData, FLASH_SECTOR_BYTES));

    ASSERT(FlashEraseSector(testOffset));
    ASSERT(FlashProgram(testOffset, randomData, FLASH_SECTOR_BYTES));
    ASSERT(FlashRead(testOffset, readData, FLASH_SECTOR_BYTES));
    ASSERT(memcmp(randomData, readData, FLASH_SECTOR_BYTES) == 0);
    printf("FLASH random data verify: PASS\n");

    ASSERT(FlashEraseSector(testOffset));
    ASSERT(FlashProgram(testOffset, originalData, FLASH_SECTOR_BYTES));
    ASSERT(FlashRead(testOffset, readData, FLASH_SECTOR_BYTES));
    ASSERT(memcmp(originalData, readData, FLASH_SECTOR_BYTES) == 0);
    printf("FLASH original data restore: PASS\n");
    printf("FLASH TEST PASS\n");

    SRAM_FREE(readData);
    SRAM_FREE(randomData);
    SRAM_FREE(originalData);
}
