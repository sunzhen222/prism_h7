#include "drv_psram.h"

#include <stdbool.h>
#include <stdio.h>

#include "drv_qspi.h"
#include "stm32h7xx_hal.h"
#include "test_cmd.h"
#include "user_assert.h"
#include "user_memory.h"

#define PSRAM_CMD_RESET_ENABLE 0x66U
#define PSRAM_CMD_RESET        0x99U
#define PSRAM_CMD_QUAD_READ    0xEBU
#define PSRAM_CMD_QUAD_WRITE   0x38U
#define PSRAM_TIMEOUT_MS       1000U
#define PSRAM_REFRESH_CYCLES   256U
#define PSRAM_TEST_BUFFER_BYTES (1U * 1024U * 1024U)

static bool g_psramReady;

static bool PsramControllerInit(void);
static bool PsramSendCommand(uint32_t instruction, uint32_t instructionMode);
static bool PsramReset(void);
static bool PsramEnableMemoryMapped(void);
static void PsramTestFunc(int argc, char *argv[]);
static uint32_t PsramTestPattern(uint32_t wordIndex, uint32_t pass);
static void PsramPerformanceTest(volatile uint32_t *psram,
                                 uint32_t wordCount,
                                 uint32_t byteCount);
static void PsramPrintBandwidth(const char *operation, uint32_t byteCount,
                                uint32_t elapsedCycles);

void PsramInit(void)
{
    ASSERT(PsramControllerInit());
    ASSERT(PsramReset());
    ASSERT(PsramEnableMemoryMapped());
    g_psramReady = true;
    RegisterTestCmd("psram test", PsramTestFunc);
}

bool PsramIsReady(void)
{
    return g_psramReady;
}

static bool PsramControllerInit(void)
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
        .ClockPrescaler = 1,
        .SampleShifting = HAL_OSPI_SAMPLE_SHIFTING_HALFCYCLE,
        .DelayHoldQuarterCycle = HAL_OSPI_DHQC_DISABLE,
        .ChipSelectBoundary = 0,
        .DelayBlockBypass = HAL_OSPI_DELAY_BLOCK_BYPASSED,
        .MaxTran = 0,
        .Refresh = PSRAM_REFRESH_CYCLES - 1U,
    };

    return QspiInit(&hospi2, OCTOSPI2, &config);
}

static bool PsramSendCommand(uint32_t instruction, uint32_t instructionMode)
{
    OSPI_RegularCmdTypeDef command = {0};

    command.OperationType = HAL_OSPI_OPTYPE_COMMON_CFG;
    command.FlashId = HAL_OSPI_FLASH_ID_1;
    command.Instruction = instruction;
    command.InstructionMode = instructionMode;
    command.InstructionSize = HAL_OSPI_INSTRUCTION_8_BITS;
    command.InstructionDtrMode = HAL_OSPI_INSTRUCTION_DTR_DISABLE;
    command.AddressMode = HAL_OSPI_ADDRESS_NONE;
    command.AlternateBytesMode = HAL_OSPI_ALTERNATE_BYTES_NONE;
    command.DataMode = HAL_OSPI_DATA_NONE;
    command.DQSMode = HAL_OSPI_DQS_DISABLE;
    command.SIOOMode = HAL_OSPI_SIOO_INST_EVERY_CMD;

    return HAL_OSPI_Command(&hospi2, &command, PSRAM_TIMEOUT_MS) == HAL_OK;
}

static bool PsramReset(void)
{
    /* Recover from either QPI or the power-on SPI mode. */
    if (!PsramSendCommand(PSRAM_CMD_RESET_ENABLE,
                          HAL_OSPI_INSTRUCTION_4_LINES) ||
            !PsramSendCommand(PSRAM_CMD_RESET,
                              HAL_OSPI_INSTRUCTION_4_LINES)) {
        return false;
    }
    HAL_Delay(1U);

    if (!PsramSendCommand(PSRAM_CMD_RESET_ENABLE,
                          HAL_OSPI_INSTRUCTION_1_LINE) ||
            !PsramSendCommand(PSRAM_CMD_RESET,
                              HAL_OSPI_INSTRUCTION_1_LINE)) {
        return false;
    }
    HAL_Delay(1U);
    return true;
}

static bool PsramEnableMemoryMapped(void)
{
    OSPI_RegularCmdTypeDef command = {0};
    OSPI_MemoryMappedTypeDef memoryMappedConfig = {0};

    command.FlashId = HAL_OSPI_FLASH_ID_1;
    command.Instruction = PSRAM_CMD_QUAD_READ;
    command.InstructionMode = HAL_OSPI_INSTRUCTION_1_LINE;
    command.InstructionSize = HAL_OSPI_INSTRUCTION_8_BITS;
    command.InstructionDtrMode = HAL_OSPI_INSTRUCTION_DTR_DISABLE;
    command.AddressMode = HAL_OSPI_ADDRESS_4_LINES;
    command.AddressSize = HAL_OSPI_ADDRESS_24_BITS;
    command.AddressDtrMode = HAL_OSPI_ADDRESS_DTR_DISABLE;
    command.AlternateBytesMode = HAL_OSPI_ALTERNATE_BYTES_NONE;
    command.DataMode = HAL_OSPI_DATA_4_LINES;
    command.DataDtrMode = HAL_OSPI_DATA_DTR_DISABLE;
    command.DummyCycles = 6U;
    command.DQSMode = HAL_OSPI_DQS_DISABLE;
    command.SIOOMode = HAL_OSPI_SIOO_INST_EVERY_CMD;
    command.OperationType = HAL_OSPI_OPTYPE_READ_CFG;
    if (HAL_OSPI_Command(&hospi2, &command, PSRAM_TIMEOUT_MS) != HAL_OK) {
        return false;
    }

    command.OperationType = HAL_OSPI_OPTYPE_WRITE_CFG;
    command.Instruction = PSRAM_CMD_QUAD_WRITE;
    command.DummyCycles = 0U;
    /* STM32H72x/73x erratum 2.8.6 requires DQSE for mapped writes,
       even when the external memory has no DQS pin. */
    command.DQSMode = HAL_OSPI_DQS_ENABLE;
    if (HAL_OSPI_Command(&hospi2, &command, PSRAM_TIMEOUT_MS) != HAL_OK) {
        return false;
    }

    memoryMappedConfig.TimeOutActivation = HAL_OSPI_TIMEOUT_COUNTER_ENABLE;
    memoryMappedConfig.TimeOutPeriod = PSRAM_REFRESH_CYCLES - 1U;
    return HAL_OSPI_MemoryMapped(&hospi2, &memoryMappedConfig) == HAL_OK;
}

static void PsramTestFunc(int argc, char *argv[])
{
    uint8_t *testBuffer;
    volatile uint32_t *psram;
    volatile uint16_t *psramHalfWord;
    volatile uint8_t *psramByte;
    const uint32_t wordCount =
        PSRAM_TEST_BUFFER_BYTES / sizeof(uint32_t);

    (void)argc;
    (void)argv;

    testBuffer = EXT_MALLOC(PSRAM_TEST_BUFFER_BYTES);
    psram = (volatile uint32_t *)testBuffer;
    psramHalfWord = (volatile uint16_t *)testBuffer;
    psramByte = (volatile uint8_t *)testBuffer;

    printf("PSRAM allocated buffer test: 0x%08lx-0x%08lx\n",
           (unsigned long)(uintptr_t)testBuffer,
           (unsigned long)((uintptr_t)testBuffer
                           + PSRAM_TEST_BUFFER_BYTES - 1U));

    for (uint32_t pass = 0U; pass < 2U; pass++) {
        for (uint32_t i = 0U; i < wordCount; i++) {
            psram[i] = PsramTestPattern(i, pass);
        }
        __DSB();

        for (uint32_t i = 0U; i < wordCount; i++) {
            uint32_t expected = PsramTestPattern(i, pass);
            uint32_t actual = psram[i];

            if (actual != expected) {
                printf("PSRAM FAIL: addr=0x%08lx expected=0x%08lx actual=0x%08lx\n",
                       (unsigned long)((uintptr_t)testBuffer +
                                       (i * sizeof(uint32_t))),
                       (unsigned long)expected, (unsigned long)actual);
                goto exit;
            }
        }
    }

    psramByte[0] = 0x5AU;
    psramByte[PSRAM_TEST_BUFFER_BYTES - 1U] = 0xA5U;
    psramHalfWord[1] = 0x3CC3U;
    psramHalfWord[(PSRAM_TEST_BUFFER_BYTES / sizeof(uint16_t)) - 2U] =
        0xC33CU;
    __DSB();
    if ((psramByte[0] != 0x5AU) ||
            (psramByte[PSRAM_TEST_BUFFER_BYTES - 1U] != 0xA5U) ||
            (psramHalfWord[1] != 0x3CC3U) ||
            (psramHalfWord[(PSRAM_TEST_BUFFER_BYTES /
                            sizeof(uint16_t)) - 2U] !=
             0xC33CU)) {
        printf("PSRAM FAIL: byte/half-word mapped access\n");
        goto exit;
    }

    printf("PSRAM PASS: %lu bytes verified\n",
           (unsigned long)PSRAM_TEST_BUFFER_BYTES);
    PsramPerformanceTest(psram, wordCount, PSRAM_TEST_BUFFER_BYTES);

exit:
    EXT_FREE(testBuffer);
}

static uint32_t PsramTestPattern(uint32_t wordIndex, uint32_t pass)
{
    uint32_t value = wordIndex * 0x9E3779B9U;

    value ^= value >> 16U;
    value ^= 0xA5A5A5A5U;
    return (pass == 0U) ? value : ~value;
}

static void PsramPerformanceTest(volatile uint32_t *psram,
                                 uint32_t wordCount,
                                 uint32_t byteCount)
{
    uint32_t startCycles;
    uint32_t elapsedCycles;
    uint32_t checksum = 0U;

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    startCycles = DWT->CYCCNT;
    for (uint32_t i = 0U; i < wordCount; i++) {
        psram[i] = 0x5AA5A55AU;
    }
    __DSB();
    elapsedCycles = DWT->CYCCNT - startCycles;
    PsramPrintBandwidth("sequential write32", byteCount,
                        elapsedCycles);

    startCycles = DWT->CYCCNT;
    for (uint32_t i = 0U; i < wordCount; i++) {
        checksum += psram[i];
    }
    __DSB();
    elapsedCycles = DWT->CYCCNT - startCycles;
    PsramPrintBandwidth("sequential read32", byteCount,
                        elapsedCycles);
    printf("PSRAM benchmark checksum: 0x%08lx\n",
           (unsigned long)checksum);
}

static void PsramPrintBandwidth(const char *operation, uint32_t byteCount,
                                uint32_t elapsedCycles)
{
    uint32_t elapsedUs = elapsedCycles / (SystemCoreClock / 1000000U);
    uint64_t bandwidthX10;

    if (elapsedUs == 0U) {
        elapsedUs = 1U;
    }
    bandwidthX10 = ((uint64_t)byteCount * 10000000ULL) /
                   ((uint64_t)elapsedUs * 1024ULL * 1024ULL);
    printf("PSRAM %-18s: %lu bytes, %lu us, %lu.%lu MiB/s\n",
           operation, (unsigned long)byteCount, (unsigned long)elapsedUs,
           (unsigned long)(bandwidthX10 / 10ULL),
           (unsigned long)(bandwidthX10 % 10ULL));
}
