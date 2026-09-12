#ifndef DRV_POWER_SWITCH_H
#define DRV_POWER_SWITCH_H

#include <stdbool.h>

void PowerSwitchInit(void);
bool PowerSwitchWifiIsOn(void);
void PowerSwitchSetWifi(bool on);

#endif
