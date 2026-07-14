#include "drv_qspi.h"

#include <stdio.h>

#include "main.h"
#include "test_cmd.h"
#include "user_assert.h"

#define PSRAM_CMD_RESET_ENABLE              0x66U
#define PSRAM_CMD_RESET                     0x99U
#define PSRAM_CMD_QUAD_READ                 0xEBU
#define PSRAM_CMD_QUAD_WRITE                0x38U
#define PSRAM_TIMEOUT_MS                    1000U
#define PSRAM_REFRESH_CYCLES                256U

OSPI_HandleTypeDef hospi1;
OSPI_HandleTypeDef hospi2;

static void Octospi1Init(void);
static void Octospi2Init(void);
static bool PsramSendCommand(uint32_t instruction, uint32_t instructionMode);
static bool PsramReset(void);
static bool PsramEnableMemoryMapped(void);
static void PsramTestFunc(int argc, char *argv[]);
static uint32_t PsramTestPattern(uint32_t wordIndex, uint32_t pass);

void HAL_OSPI_MspInit(OSPI_HandleTypeDef *ospi)
{
    GPIO_InitTypeDef gpioInit = {0};
    RCC_PeriphCLKInitTypeDef clockInit = {0};

    if ((ospi->Instance != OCTOSPI1) && (ospi->Instance != OCTOSPI2)) {
        return;
    }

    clockInit.PeriphClockSelection = RCC_PERIPHCLK_OSPI;
    clockInit.OspiClockSelection = RCC_OSPICLKSOURCE_D1HCLK;
    ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);
    __HAL_RCC_OCTOSPIM_CLK_ENABLE();

    if (ospi->Instance == OCTOSPI1) {
        __HAL_RCC_OSPI1_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();
        __HAL_RCC_GPIOB_CLK_ENABLE();
        __HAL_RCC_GPIOD_CLK_ENABLE();
        __HAL_RCC_GPIOG_CLK_ENABLE();

        gpioInit.Pin = GPIO_PIN_1;
        gpioInit.Mode = GPIO_MODE_AF_PP;
        gpioInit.Pull = GPIO_NOPULL;
        gpioInit.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
        gpioInit.Alternate = GPIO_AF9_OCTOSPIM_P1;
        HAL_GPIO_Init(GPIOA, &gpioInit);

        gpioInit.Pin = GPIO_PIN_2 | GPIO_PIN_3;
        gpioInit.Alternate = GPIO_AF6_OCTOSPIM_P1;
        HAL_GPIO_Init(GPIOA, &gpioInit);

        gpioInit.Pin = GPIO_PIN_2;
        gpioInit.Alternate = GPIO_AF9_OCTOSPIM_P1;
        HAL_GPIO_Init(GPIOB, &gpioInit);

        gpioInit.Pin = GPIO_PIN_12;
        HAL_GPIO_Init(GPIOD, &gpioInit);

        gpioInit.Pin = GPIO_PIN_6;
        gpioInit.Alternate = GPIO_AF10_OCTOSPIM_P1;
        HAL_GPIO_Init(GPIOG, &gpioInit);
    } else {
        __HAL_RCC_OSPI2_CLK_ENABLE();
        __HAL_RCC_GPIOF_CLK_ENABLE();
        __HAL_RCC_GPIOG_CLK_ENABLE();

        gpioInit.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3
                       | GPIO_PIN_4;
        gpioInit.Mode = GPIO_MODE_AF_PP;
        gpioInit.Pull = GPIO_NOPULL;
        gpioInit.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
        gpioInit.Alternate = GPIO_AF9_OCTOSPIM_P2;
        HAL_GPIO_Init(GPIOF, &gpioInit);

        gpioInit.Pin = GPIO_PIN_12;
        gpioInit.Alternate = GPIO_AF3_OCTOSPIM_P2;
        HAL_GPIO_Init(GPIOG, &gpioInit);
    }
}

void QspiInit(void)
{
    Octospi1Init();
    Octospi2Init();
    ASSERT(PsramReset());
    ASSERT(PsramEnableMemoryMapped());
    RegisterTestCmd("psram test", PsramTestFunc);
}

static void Octospi1Init(void)
{
    OSPIM_CfgTypeDef ospiManagerConfig = {0};

    hospi1.Instance = OCTOSPI1;
    hospi1.Init.FifoThreshold = 1;
    hospi1.Init.DualQuad = HAL_OSPI_DUALQUAD_DISABLE;
    hospi1.Init.MemoryType = HAL_OSPI_MEMTYPE_MICRON;
    hospi1.Init.DeviceSize = 32;
    hospi1.Init.ChipSelectHighTime = 1;
    hospi1.Init.FreeRunningClock = HAL_OSPI_FREERUNCLK_DISABLE;
    hospi1.Init.ClockMode = HAL_OSPI_CLOCK_MODE_0;
    hospi1.Init.WrapSize = HAL_OSPI_WRAP_NOT_SUPPORTED;
    hospi1.Init.ClockPrescaler = 1;
    hospi1.Init.SampleShifting = HAL_OSPI_SAMPLE_SHIFTING_NONE;
    hospi1.Init.DelayHoldQuarterCycle = HAL_OSPI_DHQC_DISABLE;
    hospi1.Init.ChipSelectBoundary = 0;
    hospi1.Init.DelayBlockBypass = HAL_OSPI_DELAY_BLOCK_BYPASSED;
    hospi1.Init.MaxTran = 0;
    hospi1.Init.Refresh = 0;
    ASSERT(HAL_OSPI_Init(&hospi1) == HAL_OK);

    ospiManagerConfig.ClkPort = 1;
    ospiManagerConfig.NCSPort = 1;
    ospiManagerConfig.IOLowPort = HAL_OSPIM_IOPORT_1_LOW;
    ASSERT(HAL_OSPIM_Config(&hospi1, &ospiManagerConfig,
                            HAL_OSPI_TIMEOUT_DEFAULT_VALUE) == HAL_OK);
}

static void Octospi2Init(void)
{
    OSPIM_CfgTypeDef ospiManagerConfig = {0};

    hospi2.Instance = OCTOSPI2;
    hospi2.Init.FifoThreshold = 1;
    hospi2.Init.DualQuad = HAL_OSPI_DUALQUAD_DISABLE;
    hospi2.Init.MemoryType = HAL_OSPI_MEMTYPE_MICRON;
    hospi2.Init.DeviceSize = 23;
    hospi2.Init.ChipSelectHighTime = 2;
    hospi2.Init.FreeRunningClock = HAL_OSPI_FREERUNCLK_DISABLE;
    hospi2.Init.ClockMode = HAL_OSPI_CLOCK_MODE_0;
    hospi2.Init.WrapSize = HAL_OSPI_WRAP_NOT_SUPPORTED;
    hospi2.Init.ClockPrescaler = 2;
    hospi2.Init.SampleShifting = HAL_OSPI_SAMPLE_SHIFTING_HALFCYCLE;
    hospi2.Init.DelayHoldQuarterCycle = HAL_OSPI_DHQC_DISABLE;
    hospi2.Init.ChipSelectBoundary = 0;
    hospi2.Init.DelayBlockBypass = HAL_OSPI_DELAY_BLOCK_BYPASSED;
    hospi2.Init.MaxTran = 0;
    hospi2.Init.Refresh = PSRAM_REFRESH_CYCLES - 1U;
    ASSERT(HAL_OSPI_Init(&hospi2) == HAL_OK);

    ospiManagerConfig.ClkPort = 2;
    ospiManagerConfig.NCSPort = 2;
    ospiManagerConfig.IOLowPort = HAL_OSPIM_IOPORT_2_LOW;
    ASSERT(HAL_OSPIM_Config(&hospi2, &ospiManagerConfig,
                            HAL_OSPI_TIMEOUT_DEFAULT_VALUE) == HAL_OK);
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
    volatile uint32_t *psram = (volatile uint32_t *)PSRAM_MEMORY;
    volatile uint16_t *psramHalfWord = (volatile uint16_t *)PSRAM_MEMORY;
    const uint32_t wordCount = PSRAM_SIZE_BYTES / sizeof(uint32_t);

    (void)argc;
    (void)argv;

    printf("PSRAM memory-mapped destructive test: 0x%08lx-0x%08lx\n",
           (unsigned long)PSRAM_BASE_ADDRESS,
           (unsigned long)(PSRAM_BASE_ADDRESS + PSRAM_SIZE_BYTES - 1U));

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
                       (unsigned long)(PSRAM_BASE_ADDRESS +
                                       (i * sizeof(uint32_t))),
                       (unsigned long)expected, (unsigned long)actual);
                return;
            }
        }
    }

    PSRAM_MEMORY[0] = 0x5AU;
    PSRAM_MEMORY[PSRAM_SIZE_BYTES - 1U] = 0xA5U;
    psramHalfWord[1] = 0x3CC3U;
    psramHalfWord[(PSRAM_SIZE_BYTES / sizeof(uint16_t)) - 2U] = 0xC33CU;
    __DSB();
    if ((PSRAM_MEMORY[0] != 0x5AU) ||
            (PSRAM_MEMORY[PSRAM_SIZE_BYTES - 1U] != 0xA5U) ||
            (psramHalfWord[1] != 0x3CC3U) ||
            (psramHalfWord[(PSRAM_SIZE_BYTES / sizeof(uint16_t)) - 2U] !=
             0xC33CU)) {
        printf("PSRAM FAIL: byte/half-word mapped access\n");
        return;
    }

    printf("PSRAM PASS: %lu bytes verified\n",
           (unsigned long)PSRAM_SIZE_BYTES);
}

static uint32_t PsramTestPattern(uint32_t wordIndex, uint32_t pass)
{
    uint32_t value = wordIndex * 0x9E3779B9U;

    value ^= value >> 16U;
    value ^= 0xA5A5A5A5U;
    return (pass == 0U) ? value : ~value;
}
