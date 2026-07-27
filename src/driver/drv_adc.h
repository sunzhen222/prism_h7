#ifndef DRV_ADC_H
#define DRV_ADC_H

#include <stdint.h>

void AdcInit(void);
uint32_t GetHardwareVersionAdcValue(void);
uint32_t GetBatteryAdcValue(void);
int32_t GetMcuTemperatureCx10(void);

#endif
