#include "drv_power_switch.h"

#include "drv_gpio.h"

#define POWER_WIFI_GPIO GPIOD
#define POWER_WIFI_PIN  GPIO_PIN_2

void PowerSwitchInit(void)
{
    SetGpioOutput(POWER_WIFI_GPIO, POWER_WIFI_PIN, GPIO_PIN_RESET);
}

void PowerSwitchSetWifi(bool on)
{
    HAL_GPIO_WritePin(POWER_WIFI_GPIO, POWER_WIFI_PIN,
                      on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

bool PowerSwitchWifiIsOn(void)
{
    return (POWER_WIFI_GPIO->ODR & POWER_WIFI_PIN) != 0;
}
