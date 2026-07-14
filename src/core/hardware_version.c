#include "hardware_version.h"

#include <stdbool.h>

#include "drv_adc.h"

uint32_t GetHardwareVersion(void)
{
    static bool initialized;
    static uint32_t hardwareVersion = HW_VER_UNKNOWN;

    if (initialized) {
        return hardwareVersion;
    }

    uint32_t adcValue = GetHardwareVersionAdcValue();

    if ((adcValue > 2000U) && (adcValue < 2100U)) {
        hardwareVersion = HW_VER_1_0;
    } else if ((adcValue >= 2100U) && (adcValue < 2200U)) {
        hardwareVersion = HW_VER_1_1;
    } else if ((adcValue >= 2200U) && (adcValue < 2300U)) {
        hardwareVersion = HW_VER_1_2;
    } else if ((adcValue >= 2300U) && (adcValue < 2400U)) {
        hardwareVersion = HW_VER_1_3;
    }

    initialized = true;
    return hardwareVersion;
}

const char *GetHardwareVersionString(void)
{
    switch (GetHardwareVersion()) {
    case HW_VER_1_0:
        return "V 1.0";
    case HW_VER_1_1:
        return "V 1.1";
    case HW_VER_1_2:
        return "V 1.2";
    case HW_VER_1_3:
        return "V 1.3";
    default:
        return "unknown";
    }
}
