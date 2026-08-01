#include "battery.h"

#include <stdio.h>

#include "drv_adc.h"
#include "stm32h7xx_hal.h"
#include "test_cmd.h"
#include "ui_msg.h"
#include "user_utils.h"

#define BATTERY_PERCENT_MIN_MV          3600
#define BATTERY_PERCENT_MAX_MV          4000
#define BATTERY_ADC_REF_MV              3300
#define BATTERY_ADC_MAX_VALUE           4095
#define BATTERY_DIVIDER_FACTOR          2

#define USB_DETECT_GPIO                 GPIOF
#define USB_DETECT_PIN                  GPIO_PIN_8
#define CHRG_GPIO                       GPIOF
#define CHRG_PIN                        GPIO_PIN_9

static uint32_t GetBatteryVoltageMvByAdcValue(uint32_t adcValue);
static uint32_t GetBatteryPercentByVoltageMv(uint32_t voltageMv);
static const char *GetBatteryStatusString(BatteryStatus_t status);
static void BatteryTestFunc(int argc, char *argv[]);

void BatteryInit(void)
{
    GPIO_InitTypeDef gpioInit = {0};

    __HAL_RCC_GPIOF_CLK_ENABLE();

    gpioInit.Pin = USB_DETECT_PIN;
    gpioInit.Mode = GPIO_MODE_IT_RISING_FALLING;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(USB_DETECT_GPIO, &gpioInit);
    HAL_NVIC_SetPriority(EXTI9_5_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);

    gpioInit.Pin = CHRG_PIN;
    gpioInit.Mode = GPIO_MODE_INPUT;
    gpioInit.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(CHRG_GPIO, &gpioInit);

    RegisterTestCmd("battery", BatteryTestFunc);
}

uint32_t GetBatteryVoltageMv(void)
{
    uint32_t adcValue;

    adcValue = GetBatteryAdcValue();
    return GetBatteryVoltageMvByAdcValue(adcValue);
}

uint32_t GetBatteryPercent(void)
{
    uint32_t voltageMv;

    voltageMv = GetBatteryVoltageMv();
    return GetBatteryPercentByVoltageMv(voltageMv);
}

BatteryStatus_t GetBatteryStatus(void)
{
    GPIO_PinState usbDetect;
    GPIO_PinState chrg;

    usbDetect = HAL_GPIO_ReadPin(USB_DETECT_GPIO, USB_DETECT_PIN);
    chrg = HAL_GPIO_ReadPin(CHRG_GPIO, CHRG_PIN);
    if (usbDetect == GPIO_PIN_RESET) {
        return BATTERY_STATUS_NORMAL;
    }
    if (chrg == GPIO_PIN_RESET) {
        return BATTERY_STATUS_CHARGING;
    }

    return BATTERY_STATUS_CHARGE_COMPLETE;
}

void SendBatteryInfoToUi(void)
{
    uint32_t batteryPercent;
    BatteryStatus_t batteryStatus;

    batteryPercent = GetBatteryPercent();
    batteryStatus = GetBatteryStatus();
    SendUiMsg(UI_MSG_CODE_BATTERY_PERCENT, &batteryPercent, sizeof(batteryPercent));
    SendUiMsg(UI_MSG_CODE_CHARGING, &batteryStatus, sizeof(batteryStatus));
}

static uint32_t GetBatteryVoltageMvByAdcValue(uint32_t adcValue)
{
    return adcValue * BATTERY_ADC_REF_MV * BATTERY_DIVIDER_FACTOR
           / BATTERY_ADC_MAX_VALUE;
}

static uint32_t GetBatteryPercentByVoltageMv(uint32_t voltageMv)
{
    if (voltageMv <= BATTERY_PERCENT_MIN_MV) {
        return 0;
    }
    if (voltageMv >= BATTERY_PERCENT_MAX_MV) {
        return 100;
    }

    return (voltageMv - BATTERY_PERCENT_MIN_MV) * 100
           / (BATTERY_PERCENT_MAX_MV - BATTERY_PERCENT_MIN_MV);
}

static const char *GetBatteryStatusString(BatteryStatus_t status)
{
    if (status == BATTERY_STATUS_CHARGING) {
        return "charging";
    }
    if (status == BATTERY_STATUS_CHARGE_COMPLETE) {
        return "charge complete";
    }
    return "normal";
}

static void BatteryTestFunc(int argc, char *argv[])
{
    uint32_t adcValue;
    uint32_t voltageMv;
    uint32_t percent;
    BatteryStatus_t status;
    const char *statusString;

    UNUSED(argc);
    UNUSED(argv);
    adcValue = GetBatteryAdcValue();
    voltageMv = GetBatteryVoltageMvByAdcValue(adcValue);
    percent = GetBatteryPercentByVoltageMv(voltageMv);
    status = GetBatteryStatus();
    statusString = GetBatteryStatusString(status);
    printf("battery adc:%lu, voltage:%lu mv, percent:%lu%%, status:%s\n",
           (unsigned long)adcValue, (unsigned long)voltageMv,
           (unsigned long)percent, statusString);
}
