#include "drv_adc.h"

#include "stm32h7xx_hal.h"
#include "user_assert.h"

#define SAMPLE_COUNT 100

static ADC_HandleTypeDef hadc1;
static ADC_HandleTypeDef hadc3;

void AdcInit(void)
{
    GPIO_InitTypeDef gpioInit = {0};
    RCC_PeriphCLKInitTypeDef clockInit = {0};

    hadc1.Instance = ADC1;
    hadc1.Init.ClockPrescaler = ADC_CLOCK_ASYNC_DIV4;
    hadc1.Init.Resolution = ADC_RESOLUTION_12B;
    hadc1.Init.ScanConvMode = ADC_SCAN_DISABLE;
    hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
    hadc1.Init.LowPowerAutoWait = DISABLE;
    hadc1.Init.ContinuousConvMode = DISABLE;
    hadc1.Init.NbrOfConversion = 1;
    hadc1.Init.DiscontinuousConvMode = DISABLE;
    hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
    hadc1.Init.ConversionDataManagement = ADC_CONVERSIONDATA_DR;
    hadc1.Init.Overrun = ADC_OVR_DATA_PRESERVED;
    hadc1.Init.LeftBitShift = ADC_LEFTBITSHIFT_NONE;
    hadc1.Init.OversamplingMode = DISABLE;

    hadc3.Instance = ADC3;
    hadc3.Init.ClockPrescaler = ADC_CLOCK_ASYNC_DIV4;
    hadc3.Init.Resolution = ADC_RESOLUTION_12B;
    hadc3.Init.DataAlign = ADC_RIGHTBITSHIFT_NONE;
    hadc3.Init.ScanConvMode = ADC_SCAN_DISABLE;
    hadc3.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
    hadc3.Init.LowPowerAutoWait = DISABLE;
    hadc3.Init.ContinuousConvMode = DISABLE;
    hadc3.Init.NbrOfConversion = 1;
    hadc3.Init.DiscontinuousConvMode = DISABLE;
    hadc3.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    hadc3.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
    hadc3.Init.ConversionDataManagement = ADC_CONVERSIONDATA_DR;
    hadc3.Init.SamplingMode = ADC_SAMPLING_MODE_NORMAL;
    hadc3.Init.DMAContinuousRequests = DISABLE;
    hadc3.Init.Overrun = ADC_OVR_DATA_PRESERVED;
    hadc3.Init.LeftBitShift = ADC_LEFTBITSHIFT_NONE;
    hadc3.Init.OversamplingMode = DISABLE;

    clockInit.PeriphClockSelection = RCC_PERIPHCLK_ADC;
    clockInit.PLL2.PLL2M = 1;
    clockInit.PLL2.PLL2N = 45;
    clockInit.PLL2.PLL2P = 2;
    clockInit.PLL2.PLL2Q = 2;
    clockInit.PLL2.PLL2R = 2;
    clockInit.PLL2.PLL2RGE = RCC_PLL2VCIRANGE_3;
    clockInit.PLL2.PLL2VCOSEL = RCC_PLL2VCOWIDE;
    clockInit.PLL2.PLL2FRACN = 0;
    clockInit.AdcClockSelection = RCC_ADCCLKSOURCE_PLL2;
    ASSERT(HAL_RCCEx_PeriphCLKConfig(&clockInit) == HAL_OK);

    __HAL_RCC_ADC12_CLK_ENABLE();
    __HAL_RCC_ADC3_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    /* PB1 is ADC1_INP5 and carries the HW_VER resistor-divider voltage. */
    gpioInit.Pin = GPIO_PIN_1;
    gpioInit.Mode = GPIO_MODE_ANALOG;
    gpioInit.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOB, &gpioInit);

    /* PF7 is ADC3_INP3 and carries the V_IN resistor-divider voltage. */
    gpioInit.Pin = GPIO_PIN_7;
    HAL_GPIO_Init(GPIOF, &gpioInit);

    ASSERT(HAL_ADC_Init(&hadc1) == HAL_OK);
    ASSERT(HAL_ADCEx_Calibration_Start(&hadc1, ADC_CALIB_OFFSET,
                                       ADC_SINGLE_ENDED) == HAL_OK);
    ASSERT(HAL_ADC_Init(&hadc3) == HAL_OK);
    ASSERT(HAL_ADCEx_Calibration_Start(&hadc3, ADC_CALIB_OFFSET,
                                       ADC_SINGLE_ENDED) == HAL_OK);
}

uint32_t GetHardwareVersionAdcValue(void)
{
    ADC_ChannelConfTypeDef channelConfig = {0};
    uint32_t sum = 0;

    channelConfig.Channel = ADC_CHANNEL_5;
    channelConfig.Rank = ADC_REGULAR_RANK_1;
    channelConfig.SamplingTime = ADC_SAMPLETIME_64CYCLES_5;
    channelConfig.SingleDiff = ADC_SINGLE_ENDED;
    channelConfig.OffsetNumber = ADC_OFFSET_NONE;
    channelConfig.Offset = 0;
    ASSERT(HAL_ADC_ConfigChannel(&hadc1, &channelConfig) == HAL_OK);

    for (uint32_t i = 0; i < SAMPLE_COUNT; ++i) {
        ASSERT(HAL_ADC_Start(&hadc1) == HAL_OK);
        ASSERT(HAL_ADC_PollForConversion(&hadc1, 100) == HAL_OK);
        sum += HAL_ADC_GetValue(&hadc1);
        ASSERT(HAL_ADC_Stop(&hadc1) == HAL_OK);
    }

    return (sum + (SAMPLE_COUNT / 2)) / SAMPLE_COUNT;
}

uint32_t GetBatteryAdcValue(void)
{
    ADC_ChannelConfTypeDef channelConfig = {0};
    uint32_t sum = 0;

    channelConfig.Channel = ADC_CHANNEL_3;
    channelConfig.Rank = ADC_REGULAR_RANK_1;
    channelConfig.SamplingTime = ADC3_SAMPLETIME_247CYCLES_5;
    channelConfig.SingleDiff = ADC_SINGLE_ENDED;
    channelConfig.OffsetNumber = ADC_OFFSET_NONE;
    channelConfig.Offset = 0;
    ASSERT(HAL_ADC_ConfigChannel(&hadc3, &channelConfig) == HAL_OK);

    for (uint32_t index = 0; index < SAMPLE_COUNT; ++index) {
        ASSERT(HAL_ADC_Start(&hadc3) == HAL_OK);
        ASSERT(HAL_ADC_PollForConversion(&hadc3, 100) == HAL_OK);
        sum += HAL_ADC_GetValue(&hadc3);
        ASSERT(HAL_ADC_Stop(&hadc3) == HAL_OK);
    }

    return (sum + (SAMPLE_COUNT / 2)) / SAMPLE_COUNT;
}

int32_t GetMcuTemperatureCx10(void)
{
    ADC_ChannelConfTypeDef channelConfig = {0};
    uint32_t adcValue;

    channelConfig.Channel = ADC_CHANNEL_TEMPSENSOR;
    channelConfig.Rank = ADC_REGULAR_RANK_1;
    channelConfig.SamplingTime = ADC3_SAMPLETIME_640CYCLES_5;
    channelConfig.SingleDiff = ADC_SINGLE_ENDED;
    channelConfig.OffsetNumber = ADC_OFFSET_NONE;
    channelConfig.Offset = 0;
    ASSERT(HAL_ADC_ConfigChannel(&hadc3, &channelConfig) == HAL_OK);
    ASSERT(HAL_ADC_Start(&hadc3) == HAL_OK);
    ASSERT(HAL_ADC_PollForConversion(&hadc3, 100) == HAL_OK);
    adcValue = HAL_ADC_GetValue(&hadc3);
    ASSERT(HAL_ADC_Stop(&hadc3) == HAL_OK);

    return __HAL_ADC_CALC_TEMPERATURE(TEMPSENSOR_CAL_VREFANALOG, adcValue,
                                      ADC_RESOLUTION_12B) * 10;
}
