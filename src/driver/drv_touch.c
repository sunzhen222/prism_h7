#include "drv_touch.h"

#include <stddef.h>
#include <stdio.h>

#include "cmsis_os2.h"
#include "drv_i2c.h"
#include "stm32h7xx_hal.h"

/* HAL I2C APIs use the left-shifted 7-bit device address. */
#define CST726_I2C_ADDRESS (0x1AU << 1)
#define FT6336_I2C_ADDRESS (0x38U << 1)

#define FT6336_REVERSE_X 0
#define FT6336_REVERSE_Y 0

/* prism_h7 netlist: U5.49/PF11 = TP_RST, U5.50/PF12 = TP_INT. */
#define TOUCH_RESET_GPIO GPIOF
#define TOUCH_RESET_PIN  GPIO_PIN_11
#define TOUCH_INT_GPIO   GPIOF
#define TOUCH_INT_PIN    GPIO_PIN_12

#define TOUCH_RESET_HIGH() \
    HAL_GPIO_WritePin(TOUCH_RESET_GPIO, TOUCH_RESET_PIN, GPIO_PIN_SET)
#define TOUCH_RESET_LOW() \
    HAL_GPIO_WritePin(TOUCH_RESET_GPIO, TOUCH_RESET_PIN, GPIO_PIN_RESET)

typedef enum {
    TOUCH_PAD_CHIP_CST726 = 0,
    TOUCH_PAD_CHIP_FT6336,
    TOUCH_PAD_CHIP_UNKNOWN
} TouchPadChipType;

static TouchPadChipType TouchDetectChip(void);
static int32_t Cst726GetStatus(TouchStatus_t *status);
static int32_t Ft6336GetStatus(TouchStatus_t *status);

static TouchPadIntCallbackFunc_t g_touchPadIntCallback;
static TouchPadChipType g_touchPadChipType = TOUCH_PAD_CHIP_UNKNOWN;

void TouchInit(TouchPadIntCallbackFunc_t callback)
{
    GPIO_InitTypeDef gpioInit = {0};

    __HAL_RCC_GPIOF_CLK_ENABLE();
    HAL_NVIC_DisableIRQ(EXTI15_10_IRQn);

    HAL_GPIO_WritePin(TOUCH_RESET_GPIO, TOUCH_RESET_PIN, GPIO_PIN_RESET);
    gpioInit.Pin = TOUCH_RESET_PIN;
    gpioInit.Mode = GPIO_MODE_OUTPUT_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(TOUCH_RESET_GPIO, &gpioInit);

    gpioInit.Pin = TOUCH_INT_PIN;
    gpioInit.Mode = GPIO_MODE_IT_FALLING;
    gpioInit.Pull = GPIO_PULLUP;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(TOUCH_INT_GPIO, &gpioInit);

    g_touchPadIntCallback = callback;
    TouchReset();
    g_touchPadChipType = TouchDetectChip();

    __HAL_GPIO_EXTI_CLEAR_IT(TOUCH_INT_PIN);
    HAL_NVIC_SetPriority(EXTI15_10_IRQn, 5U, 0U);
    HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
}

void TouchReset(void)
{
    TOUCH_RESET_LOW();
    osDelay(100U);
    TOUCH_RESET_HIGH();
    osDelay(100U);
}

void TouchOnOff(bool on)
{
    if (on) {
        TOUCH_RESET_HIGH();
    } else {
        TOUCH_RESET_LOW();
    }
}

int32_t TouchGetStatus(TouchStatus_t *status)
{
    if (status == NULL) {
        return -1;
    }

    if (g_touchPadChipType == TOUCH_PAD_CHIP_CST726) {
        return Cst726GetStatus(status);
    }
    if (g_touchPadChipType == TOUCH_PAD_CHIP_FT6336) {
        return Ft6336GetStatus(status);
    }

    return -1;
}

void TouchPadIntHandler(void)
{
    if (g_touchPadIntCallback != NULL) {
        g_touchPadIntCallback();
    }
}

static TouchPadChipType TouchDetectChip(void)
{
    if (HAL_I2C_IsDeviceReady(&hi2c2, CST726_I2C_ADDRESS, 2U, 100U)
            == HAL_OK) {
        printf("touch pad chip: CST726\n");
        return TOUCH_PAD_CHIP_CST726;
    }

    if (HAL_I2C_IsDeviceReady(&hi2c2, FT6336_I2C_ADDRESS, 2U, 100U)
            == HAL_OK) {
        printf("touch pad chip: FT6336\n");
        return TOUCH_PAD_CHIP_FT6336;
    }

    printf("no supported touch pad found on I2C2\n");
    return TOUCH_PAD_CHIP_UNKNOWN;
}

static int32_t Cst726GetStatus(TouchStatus_t *status)
{
    HAL_StatusTypeDef result;
    uint8_t readBuffer[7] = {0};

    result = HAL_I2C_Mem_Read(&hi2c2, CST726_I2C_ADDRESS, 0xD000U,
                              I2C_MEMADD_SIZE_16BIT, readBuffer,
                              sizeof(readBuffer), 100U);
    if (result != HAL_OK) {
        printf("CST726 I2C read error: %d\n", (int)result);
        return -1;
    }

    if (readBuffer[6] != 0xABU) {
        printf("CST726 touch data error\n");
        return -2;
    }

    status->x = (uint16_t)(((uint16_t)readBuffer[2] << 4)
                           | (readBuffer[3] & 0x0FU)) - 1U;
    status->y = (uint16_t)(TOUCH_PAD_RES_Y
                           - (((uint16_t)readBuffer[1] << 4)
                              | ((readBuffer[3] >> 4) & 0x0FU)) - 1U);
    status->touch = (readBuffer[0] & 0x0FU) == 0x06U;
    status->continueReading = false;
    //printf("x=%hu,y=%hu,touch=%d\n", status->x, status->y, status->touch);

    return 0;
}

static int32_t Ft6336GetStatus(TouchStatus_t *status)
{
    HAL_StatusTypeDef result;
    uint8_t readBuffer[5] = {0};

    result = HAL_I2C_Mem_Read(&hi2c2, FT6336_I2C_ADDRESS, 0x02U,
                              I2C_MEMADD_SIZE_8BIT, readBuffer,
                              sizeof(readBuffer), 100U);
    if (result != HAL_OK) {
        printf("FT6336 I2C read error: %d\n", (int)result);
        return -1;
    }

    status->touch = readBuffer[0] > 0U;
    status->x = (uint16_t)(((readBuffer[1] & 0x0FU) << 8)
                           | readBuffer[2]);
#if (FT6336_REVERSE_X == 1)
    status->x = TOUCH_PAD_RES_X - status->x - 1U;
#endif
    status->y = (uint16_t)(((readBuffer[3] & 0x0FU) << 8)
                           | readBuffer[4]);
#if (FT6336_REVERSE_Y == 1)
    status->y = TOUCH_PAD_RES_Y - status->y - 1U;
#endif
    status->continueReading = false;
    //printf("x=%hu,y=%hu,touch=%d\n", status->x, status->y, status->touch);

    return 0;
}
