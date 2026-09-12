#ifndef DRV_ADC_H
#define DRV_ADC_H

#include <stdint.h>
#include <stdbool.h>

void AdcInit(void);
bool AdcReadInputVoltage(uint32_t *voltageMv);
uint32_t GetHardwareVersionAdcValue(void);
uint32_t GetBatteryAdcValue(void);
int32_t GetMcuTemperatureCx10(void);

#endif
