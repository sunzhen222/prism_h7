#include "drv_rng.h"

#include <stdint.h>
#include <string.h>

#include "stm32h7xx_hal.h"
#include "user_assert.h"

static RNG_HandleTypeDef g_rng;

void RngInit(void)
{
    RCC_PeriphCLKInitTypeDef clockInit = {0};

    g_rng.Instance = RNG;
    g_rng.Init.ClockErrorDetection = RNG_CED_ENABLE;

    clockInit.PeriphClockSelection = RCC_PERIPHCLK_RNG;
    clockInit.RngClockSelection = RCC_RNGCLKSOURCE_HSI48;
    ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);
    __HAL_RCC_RNG_CLK_ENABLE();

    ASSERT(HAL_RNG_Init(&g_rng) == HAL_OK);
}

bool RngFill(void *data, size_t length)
{
    uint8_t *output = data;

    if ((data == NULL) && (length != 0U)) {
        return false;
    }

    while (length != 0U) {
        uint32_t randomValue;
        size_t copyLength = length < sizeof(randomValue) ?
                            length : sizeof(randomValue);

        if (HAL_RNG_GenerateRandomNumber(&g_rng, &randomValue) != HAL_OK) {
            return false;
        }
        memcpy(output, &randomValue, copyLength);
        output += copyLength;
        length -= copyLength;
    }
    return true;
}
