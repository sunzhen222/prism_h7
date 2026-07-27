#ifndef BATTERY_H
#define BATTERY_H

#include <stdint.h>

typedef enum {
    BATTERY_STATUS_NORMAL = 0,
    BATTERY_STATUS_CHARGING,
    BATTERY_STATUS_CHARGE_COMPLETE,
} BatteryStatus_t;

void BatteryInit(void);
uint32_t GetBatteryVoltageMv(void);
uint32_t GetBatteryPercent(void);
BatteryStatus_t GetBatteryStatus(void);
void SendBatteryInfoToUi(void);

#endif
