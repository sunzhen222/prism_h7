/**************************************************************************************************
 * Copyright (c) Larrie studio. 2020-2023. All rights reserved.
 * Description: RTOS extended functionality
 * Author: leon sun
 * Create: 2022-6-24
 *************************************************************************************************/

#ifndef RTOS_EXPAND_H
#define RTOS_EXPAND_H

#include <stdint.h>

#define TASKS_FIRE_WATER_TICK    100U

void PrintTasksStatus(void);
void ClrRunTimeStats(void);
uint32_t GetRunTimeCounter(void);
void ConfigureTimerForRunTimeStats(void);
uint32_t GetMicroSecCount(void);
void PrintTasksFireWaterData(void);

#endif
