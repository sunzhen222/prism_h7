#include "drv_gc0308.h"

#include <stddef.h>
#include <stdio.h>

#include "drv_i2c.h"
#include "main.h"

#define GC0308_I2C_ADDRESS                  (0x21U << 1U)
#define GC0308_I2C_TIMEOUT_MS               100U

#define GC0308_PWDN_GPIO                    GPIOG
#define GC0308_PWDN_PIN                     GPIO_PIN_3
#define GC0308_RESET_GPIO                   GPIOG
#define GC0308_RESET_PIN                    GPIO_PIN_4

#define GC0308_PAGE_REGISTER                0xFEU
#define GC0308_OUTPUT_FORMAT                0x24U
#define GC0308_OUTPUT_ENABLE                0x25U
#define GC0308_SYNC_MODE                    0x26U
#define GC0308_TEST_PATTERN                 0x2EU
#define GC0308_TEST_PATTERN_MASK            0x03U
#define GC0308_RGB565_FORMAT                0xA6U
#define GC0308_ALL_OUTPUTS_ENABLED          0x0FU
#define GC0308_SYNC_HSYNC_HIGH_VSYNC_LOW    0x02U

typedef struct {
    uint8_t address;
    uint8_t value;
} Gc0308Register_t;

/*
 * VGA tuning values are derived from the GC0308 data sheet and Espressif's
 * Apache-2.0 licensed esp32-camera GC0308 settings.
 */
static const Gc0308Register_t g_gc0308VgaRegisters[] = {
    {0xFEU, 0x00U}, {0xECU, 0x20U}, {0x05U, 0x00U}, {0x06U, 0x00U},
    {0x07U, 0x00U}, {0x08U, 0x00U}, {0x09U, 0x01U}, {0x0AU, 0xE8U},
    {0x0BU, 0x02U}, {0x0CU, 0x88U}, {0x0DU, 0x02U}, {0x0EU, 0x02U},
    {0x10U, 0x26U}, {0x11U, 0x0DU}, {0x12U, 0x2AU}, {0x13U, 0x00U},
    {0x14U, 0x10U}, {0x15U, 0x0AU}, {0x16U, 0x05U}, {0x17U, 0x01U},
    {0x18U, 0x44U}, {0x19U, 0x44U}, {0x1AU, 0x2AU}, {0x1BU, 0x00U},
    {0x1CU, 0x49U}, {0x1DU, 0x9AU}, {0x1EU, 0x61U}, {0x1FU, 0x00U},
    {0x20U, 0x7FU}, {0x21U, 0xFAU}, {0x22U, 0x57U}, {0x24U, 0xA2U},
    {0x25U, 0x0FU}, {0x26U, 0x03U}, {0x28U, 0x00U}, {0x2DU, 0x0AU},
    {0x2FU, 0x01U}, {0x30U, 0xF7U}, {0x31U, 0x50U}, {0x32U, 0x00U},
    {0x33U, 0x28U}, {0x34U, 0x2AU}, {0x35U, 0x28U}, {0x39U, 0x04U},
    {0x3AU, 0x20U}, {0x3BU, 0x20U}, {0x3CU, 0x00U}, {0x3DU, 0x00U},
    {0x3EU, 0x00U}, {0x3FU, 0x00U}, {0x50U, 0x14U}, {0x52U, 0x41U},
    {0x53U, 0x80U}, {0x54U, 0x80U}, {0x55U, 0x80U}, {0x56U, 0x80U},
    {0x5AU, 0x56U}, {0x5BU, 0x40U}, {0x5CU, 0x4AU}, {0x5DU, 0x12U},
    {0x5EU, 0x1AU}, {0x5FU, 0x24U}, {0x60U, 0x07U}, {0x61U, 0x15U},
    {0x62U, 0x08U}, {0x64U, 0x03U}, {0x66U, 0xE8U}, {0x67U, 0x86U},
    {0x68U, 0x82U}, {0x69U, 0x18U}, {0x6AU, 0x0FU}, {0x6BU, 0x00U},
    {0x6CU, 0x5FU}, {0x6DU, 0x8FU}, {0x6EU, 0x55U}, {0x6FU, 0x38U},
    {0x70U, 0x15U}, {0x71U, 0x33U}, {0x72U, 0xDCU}, {0x73U, 0x00U},
    {0x74U, 0x02U}, {0x75U, 0x3FU}, {0x76U, 0x02U}, {0x77U, 0x38U},
    {0x78U, 0x88U}, {0x79U, 0x81U}, {0x7AU, 0x81U}, {0x7BU, 0x22U},
    {0x7CU, 0xFFU}, {0x80U, 0x03U}, {0x8BU, 0x20U}, {0x8CU, 0x20U},
    {0x8DU, 0x20U}, {0x8EU, 0x14U}, {0x8FU, 0x10U}, {0x90U, 0x14U},
    {0x91U, 0x3CU}, {0x92U, 0x50U}, {0x93U, 0x48U}, {0x94U, 0x02U},
    {0x95U, 0x07U}, {0x96U, 0xE0U}, {0x97U, 0x40U}, {0x98U, 0xF0U},
    {0x9FU, 0x10U}, {0xA0U, 0x20U}, {0xA1U, 0x38U}, {0xA2U, 0x4EU},
    {0xA3U, 0x63U}, {0xA4U, 0x76U}, {0xA5U, 0x87U}, {0xA6U, 0xA2U},
    {0xA7U, 0xB8U}, {0xA8U, 0xCAU}, {0xA9U, 0xD8U}, {0xAAU, 0xE3U},
    {0xABU, 0xEBU}, {0xACU, 0xF0U}, {0xADU, 0xF8U}, {0xAEU, 0xFDU},
    {0xAFU, 0xFFU}, {0xB1U, 0x40U}, {0xB2U, 0x40U}, {0xB3U, 0x40U},
    {0xB6U, 0xE0U}, {0xBDU, 0x38U}, {0xBEU, 0x36U}, {0xC0U, 0x00U},
    {0xC1U, 0x10U}, {0xC2U, 0x1CU}, {0xC3U, 0x30U}, {0xC4U, 0x43U},
    {0xC5U, 0x54U}, {0xC6U, 0x65U}, {0xC7U, 0x75U}, {0xC8U, 0x93U},
    {0xC9U, 0xB0U}, {0xCAU, 0xCBU}, {0xCBU, 0xE6U}, {0xCCU, 0xFFU},
    {0xD0U, 0xCBU}, {0xD1U, 0x10U}, {0xD2U, 0x90U}, {0xD3U, 0x48U},
    {0xD5U, 0xF2U}, {0xD6U, 0x16U}, {0xD9U, 0x00U}, {0xDAU, 0x00U},
    {0xDBU, 0x92U}, {0xDCU, 0xA5U}, {0xDFU, 0x23U}, {0xE0U, 0x09U},
    {0xEDU, 0x04U}, {0xEEU, 0xA0U}, {0xEFU, 0x40U}, {0xF0U, 0x02U},
    {0xF1U, 0x01U}, {0xF2U, 0x02U}, {0xF3U, 0x30U}, {0xF7U, 0x04U},
    {0xF8U, 0x02U}, {0xF9U, 0x9FU}, {0xFAU, 0x78U},

    {0xFEU, 0x01U}, {0x00U, 0xF5U}, {0x02U, 0x20U}, {0x04U, 0x10U},
    {0x05U, 0x08U}, {0x06U, 0x20U}, {0x08U, 0x0AU}, {0x0AU, 0xA0U},
    {0x0BU, 0x60U}, {0x0CU, 0x08U}, {0x0EU, 0x44U}, {0x0FU, 0x32U},
    {0x10U, 0x41U}, {0x11U, 0x37U}, {0x12U, 0x22U}, {0x13U, 0x19U},
    {0x14U, 0x44U}, {0x15U, 0x44U}, {0x16U, 0xC2U}, {0x17U, 0xA8U},
    {0x18U, 0x18U}, {0x19U, 0x50U}, {0x1AU, 0xD8U}, {0x1BU, 0xF5U},
    {0x30U, 0x03U}, {0x31U, 0x40U}, {0x32U, 0x10U}, {0x33U, 0xE0U},
    {0x34U, 0xE0U}, {0x35U, 0x00U}, {0x36U, 0x80U}, {0x37U, 0x00U},
    {0x38U, 0x04U}, {0x39U, 0x09U}, {0x3AU, 0x12U}, {0x3BU, 0x1CU},
    {0x3CU, 0x28U}, {0x3DU, 0x31U}, {0x3EU, 0x44U}, {0x3FU, 0x57U},
    {0x40U, 0x6CU}, {0x41U, 0x81U}, {0x42U, 0x94U}, {0x43U, 0xA7U},
    {0x44U, 0xB8U}, {0x45U, 0xD6U}, {0x46U, 0xEEU}, {0x47U, 0x0DU},
    {0x62U, 0xF7U}, {0x63U, 0x68U}, {0x64U, 0xD3U}, {0x65U, 0xD3U},
    {0x66U, 0x60U}, {0x70U, 0x40U}, {0x71U, 0x58U}, {0x72U, 0x30U},
    {0x73U, 0x48U}, {0x74U, 0x20U}, {0x75U, 0x60U}, {0x77U, 0x20U},
    {0x78U, 0x32U},

    {0xFEU, 0x00U}, {0x01U, 0x32U}, {0x02U, 0x0CU}, {0x0FU, 0x01U},
    {0xE2U, 0x00U}, {0xE3U, 0x78U}, {0xE4U, 0x00U}, {0xE5U, 0xFEU},
    {0xE6U, 0x01U}, {0xE7U, 0xE0U}, {0xE8U, 0x01U}, {0xE9U, 0xE0U},
    {0xEAU, 0x01U}, {0xEBU, 0xE0U}, {0xFEU, 0x00U},
};

static uint8_t g_gc0308ChipId;

static void Gc0308GpioInit(void);
static void Gc0308HardwareReset(void);
static void Gc0308PrintBusDiagnostics(void);
static bool Gc0308WriteRegister(uint8_t address, uint8_t value);
static bool Gc0308WriteTable(const Gc0308Register_t *registers,
                             size_t registerCount);

bool Gc0308Init(void)
{
    uint8_t outputFormat;

    Gc0308GpioInit();
    Gc0308HardwareReset();

    if (HAL_I2C_IsDeviceReady(&hi2c4, GC0308_I2C_ADDRESS, 3U,
                              GC0308_I2C_TIMEOUT_MS) != HAL_OK) {
        Gc0308PrintBusDiagnostics();
        return false;
    }

    if (!Gc0308WriteRegister(GC0308_PAGE_REGISTER, 0x00U)) {
        printf("camera: gc0308 page select failed, i2c error=0x%08lx\n",
               (unsigned long)HAL_I2C_GetError(&hi2c4));
        return false;
    }
    if (!Gc0308ReadRegister(0x00U, &g_gc0308ChipId)) {
        printf("camera: gc0308 id read failed, i2c error=0x%08lx\n",
               (unsigned long)HAL_I2C_GetError(&hi2c4));
        return false;
    }
    if (g_gc0308ChipId != GC0308_CHIP_ID) {
        printf("camera: unexpected gc0308 id=0x%02x expected=0x%02x\n",
               g_gc0308ChipId, GC0308_CHIP_ID);
        return false;
    }

    if (!Gc0308WriteRegister(GC0308_PAGE_REGISTER, 0xF0U)) {
        return false;
    }
    HAL_Delay(80U);

    if (!Gc0308WriteTable(g_gc0308VgaRegisters,
                          sizeof(g_gc0308VgaRegisters)
                          / sizeof(g_gc0308VgaRegisters[0]))) {
        return false;
    }

    if (!Gc0308WriteRegister(GC0308_PAGE_REGISTER, 0x00U)
            || !Gc0308WriteRegister(GC0308_OUTPUT_FORMAT,
                                    GC0308_RGB565_FORMAT)
            || !Gc0308WriteRegister(GC0308_OUTPUT_ENABLE,
                                    GC0308_ALL_OUTPUTS_ENABLED)
            || !Gc0308WriteRegister(GC0308_SYNC_MODE,
                                    GC0308_SYNC_HSYNC_HIGH_VSYNC_LOW)
            || !Gc0308ReadRegister(GC0308_OUTPUT_FORMAT, &outputFormat)) {
        return false;
    }

    HAL_Delay(80U);
    return outputFormat == GC0308_RGB565_FORMAT;
}

bool Gc0308SetTestPattern(bool enable)
{
    uint8_t value;

    if (!Gc0308WriteRegister(GC0308_PAGE_REGISTER, 0x00U)
            || !Gc0308ReadRegister(GC0308_TEST_PATTERN, &value)) {
        return false;
    }

    value &= (uint8_t)~GC0308_TEST_PATTERN_MASK;
    if (enable) {
        value |= 0x01U;
    }
    return Gc0308WriteRegister(GC0308_TEST_PATTERN, value);
}

bool Gc0308ReadRegister(uint8_t address, uint8_t *value)
{
    if (value == NULL) {
        return false;
    }

    return HAL_I2C_Mem_Read(&hi2c4, GC0308_I2C_ADDRESS, address,
                            I2C_MEMADD_SIZE_8BIT, value, 1U,
                            GC0308_I2C_TIMEOUT_MS) == HAL_OK;
}

uint8_t Gc0308GetChipId(void)
{
    return g_gc0308ChipId;
}

static void Gc0308GpioInit(void)
{
    GPIO_InitTypeDef gpioInit = {0};

    __HAL_RCC_GPIOG_CLK_ENABLE();
    HAL_GPIO_WritePin(GC0308_PWDN_GPIO, GC0308_PWDN_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GC0308_RESET_GPIO, GC0308_RESET_PIN, GPIO_PIN_RESET);

    gpioInit.Pin = GC0308_PWDN_PIN | GC0308_RESET_PIN;
    gpioInit.Mode = GPIO_MODE_OUTPUT_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOG, &gpioInit);
}

static void Gc0308HardwareReset(void)
{
    HAL_GPIO_WritePin(GC0308_PWDN_GPIO, GC0308_PWDN_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GC0308_RESET_GPIO, GC0308_RESET_PIN, GPIO_PIN_RESET);
    HAL_Delay(10);
    HAL_GPIO_WritePin(GC0308_PWDN_GPIO, GC0308_PWDN_PIN, GPIO_PIN_RESET);
    HAL_Delay(10);
    HAL_GPIO_WritePin(GC0308_RESET_GPIO, GC0308_RESET_PIN, GPIO_PIN_SET);
    HAL_Delay(20);
}

static void Gc0308PrintBusDiagnostics(void)
{
    bool deviceFound = false;

    printf("camera: no ack at i2c4 address 0x21, error=0x%08lx scl=%u sda=%u pwdn=%u reset=%u\n",
           (unsigned long)HAL_I2C_GetError(&hi2c4),
           HAL_GPIO_ReadPin(GPIOF, GPIO_PIN_14) == GPIO_PIN_SET ? 1U : 0U,
           HAL_GPIO_ReadPin(GPIOF, GPIO_PIN_15) == GPIO_PIN_SET ? 1U : 0U,
           HAL_GPIO_ReadPin(GC0308_PWDN_GPIO, GC0308_PWDN_PIN)
           == GPIO_PIN_SET ? 1U : 0U,
           HAL_GPIO_ReadPin(GC0308_RESET_GPIO, GC0308_RESET_PIN)
           == GPIO_PIN_SET ? 1U : 0U);
    printf("camera: i2c4 scan");
    for (uint32_t address = 1U; address < 0x7FU; address++) {
        if (HAL_I2C_IsDeviceReady(&hi2c4, (uint16_t)(address << 1U), 1U,
                                  10U) == HAL_OK) {
            printf(" 0x%02lx", (unsigned long)address);
            deviceFound = true;
        }
    }
    if (!deviceFound) {
        printf(" none");
    }
    printf("\n");
}

static bool Gc0308WriteRegister(uint8_t address, uint8_t value)
{
    return HAL_I2C_Mem_Write(&hi2c4, GC0308_I2C_ADDRESS, address,
                             I2C_MEMADD_SIZE_8BIT, &value, 1U,
                             GC0308_I2C_TIMEOUT_MS) == HAL_OK;
}

static bool Gc0308WriteTable(const Gc0308Register_t *registers,
                             size_t registerCount)
{
    for (size_t i = 0U; i < registerCount; i++) {
        if (!Gc0308WriteRegister(registers[i].address,
                                 registers[i].value)) {
            return false;
        }
    }
    return true;
}
