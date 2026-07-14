#include "drv_flash.h"

#include <stdio.h>
#include <string.h>

#include "drv_qspi.h"
#include "main.h"
#include "test_cmd.h"
#include "user_assert.h"

#define FLASH_CMD_WRITE_ENABLE     0x06U
#define FLASH_CMD_READ_STATUS_1    0x05U
#define FLASH_CMD_READ_STATUS_2    0x35U
#define FLASH_CMD_WRITE_STATUS_2   0x31U
#define FLASH_CMD_READ_JEDEC_ID    0x9FU
#define FLASH_CMD_RESET_ENABLE     0x66U
#define FLASH_CMD_RESET            0x99U
#define FLASH_CMD_QUAD_OUTPUT_READ 0x6BU
#define FLASH_CMD_PAGE_PROGRAM     0x02U

#define FLASH_STATUS_1_BUSY        0x01U
#define FLASH_STATUS_2_QUAD_ENABLE 0x02U
#define FLASH_JEDEC_ID_W25Q128JV   0xEF4018U
#define FLASH_TIMEOUT_MS           1000U

static uint32_t g_flashJedecId;

static bool FlashControllerInit(void);
static bool FlashCommand(uint32_t instruction, uint32_t dataMode,
                         uint32_t dataLength);
static bool FlashReadRegister(uint32_t instruction, uint8_t *value);
static bool FlashReset(void);
static bool FlashWaitReady(void);
static bool FlashEnableQuadMode(void);
static bool FlashReadId(void);
static bool FlashEnableMemoryMapped(void);
static void FlashInfoFunc(int argc, char *argv[]);

void FlashInit(void)
{
    ASSERT(FlashControllerInit());
    ASSERT(FlashReset());
    ASSERT(FlashReadId());
    ASSERT(g_flashJedecId == FLASH_JEDEC_ID_W25Q128JV);
    ASSERT(FlashEnableQuadMode());
    ASSERT(FlashEnableMemoryMapped());
    RegisterTestCmd("flash info", FlashInfoFunc);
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

static bool FlashControllerInit(void)
{
    const OSPI_InitTypeDef config = {
        .FifoThreshold = 1,
        .DualQuad = HAL_OSPI_DUALQUAD_DISABLE,
        .MemoryType = HAL_OSPI_MEMTYPE_MICRON,
        .DeviceSize = 23,
        .ChipSelectHighTime = 2,
        .FreeRunningClock = HAL_OSPI_FREERUNCLK_DISABLE,
        .ClockMode = HAL_OSPI_CLOCK_MODE_0,
        .WrapSize = HAL_OSPI_WRAP_NOT_SUPPORTED,
        .ClockPrescaler = 2,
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

static void FlashInfoFunc(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    printf("W25Q128JV JEDEC ID: 0x%06lx, mapped at 0x%08lx-0x%08lx\n",
           (unsigned long)g_flashJedecId,
           (unsigned long)FLASH_BASE_ADDRESS,
           (unsigned long)(FLASH_BASE_ADDRESS + FLASH_SIZE_BYTES - 1U));
    printf("first 16 bytes:");
    for (uint32_t i = 0U; i < 16U; i++) {
        printf(" %02x", FLASH_MEMORY[i]);
    }
    printf("\n");
}
