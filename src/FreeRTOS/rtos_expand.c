#include "rtos_expand.h"

#include <stdio.h>

#include "FreeRTOS.h"
#include "cmsis_os2.h"
#include "stm32h7xx_hal.h"
#include "task.h"
#include "user_memory.h"

#define MAX_TASK_NUM     10U
#define START_TASK_ID    2U

volatile uint32_t FreeRTOSRunTimeTicks;
uint32_t FreeRTOSRunTimeTicksBak;
TaskStatus_t *g_taskStatusArray;

static UBaseType_t g_taskStatusCount;

extern TIM_HandleTypeDef htim2;

static uint32_t FindRunTimeFromHandle(TaskHandle_t taskHandle)
{
    if (g_taskStatusArray == NULL) {
        return 0U;
    }

    for (UBaseType_t i = 0; i < g_taskStatusCount; i++) {
        if (g_taskStatusArray[i].xHandle == taskHandle) {
            return (uint32_t)g_taskStatusArray[i].ulRunTimeCounter;
        }
    }

    return 0U;
}

static UBaseType_t GetTaskStackSize(const TaskStatus_t *taskStatus)
{
    if ((taskStatus->pxStackBase == NULL) ||
            (taskStatus->pxEndOfStack < taskStatus->pxStackBase)) {
        return 0U;
    }

    return (UBaseType_t)(taskStatus->pxEndOfStack - taskStatus->pxStackBase) + 1U;
}

void PrintTasksStatus(void)
{
#if (configUSE_TRACE_FACILITY > 0)
    configRUN_TIME_COUNTER_TYPE totalRunTime = 0U;
    UBaseType_t arraySize = uxTaskGetNumberOfTasks();
    TaskStatus_t *statusArray;
    uint32_t totalSizeOfStack = 0U;

    statusArray = SramMalloc(arraySize * sizeof(TaskStatus_t));
    if (statusArray == NULL) {
        printf("Failed to allocate task status array.\n");
        return;
    }

    arraySize = uxTaskGetSystemState(statusArray, arraySize, &totalRunTime);

    printf("\n\n");
    printf("total task num :  %lu.\n", (unsigned long)arraySize);
    printf("CurrentState enum: {eRunning = 0, eReady,eBlocked,eSuspended,eDeleted,eInvalid}\n");
    printf("    TaskName\t   Task Prio\t   CurrentState\t   SizeStk\t MinStk\t   FreeStkPercent\tCPUUsedPercent\t\t\tTaskNumber\n");

    for (UBaseType_t i = 0; i < arraySize; i++) {
        UBaseType_t sizeOfStack = GetTaskStackSize(&statusArray[i]);
        uint32_t previousRunTime = FindRunTimeFromHandle(statusArray[i].xHandle);
        uint32_t taskRunTime = (uint32_t)statusArray[i].ulRunTimeCounter - previousRunTime;
        uint32_t runTimePeriod = (uint32_t)totalRunTime - FreeRTOSRunTimeTicksBak;
        uint32_t millionPercent = 0U;
        uint32_t freeStackPercent = 0U;

        totalSizeOfStack += (uint32_t)sizeOfStack * sizeof(StackType_t);
        if (runTimePeriod != 0U) {
            millionPercent = (uint32_t)((uint64_t)taskRunTime * 1000000ULL / runTimePeriod);
        }
        if (sizeOfStack != 0U) {
            freeStackPercent = (uint32_t)statusArray[i].usStackHighWaterMark * 100U /
                               (uint32_t)sizeOfStack;
        }

        printf("%12s\t %9lu\t %9d\t %8lu\t %6lu\t %8lu\t %8lu/%8lu\t %8lu/1M %8lu\n",
               statusArray[i].pcTaskName,
               (unsigned long)statusArray[i].uxCurrentPriority,
               (int)statusArray[i].eCurrentState,
               (unsigned long)((uint32_t)sizeOfStack * sizeof(StackType_t)),
               (unsigned long)((uint32_t)statusArray[i].usStackHighWaterMark * sizeof(StackType_t)),
               (unsigned long)freeStackPercent,
               (unsigned long)taskRunTime,
               (unsigned long)runTimePeriod,
               (unsigned long)millionPercent,
               (unsigned long)statusArray[i].xTaskNumber);
    }

    printf("total allocated stack size :  %lu(%lu K).\n",
           (unsigned long)totalSizeOfStack,
           (unsigned long)(totalSizeOfStack / 1024U));
    SramFree(statusArray);
#else
    printf(" Need to set configUSE_TRACE_FACILITY to 1.\n");
#endif
}

void ClrRunTimeStats(void)
{
    configRUN_TIME_COUNTER_TYPE totalRunTime = 0U;
    UBaseType_t arraySize = uxTaskGetNumberOfTasks();
    TaskStatus_t *statusArray;

    statusArray = SramMalloc(arraySize * sizeof(TaskStatus_t));
    if (statusArray == NULL) {
        printf("Failed to allocate task status array.\n");
        return;
    }

    arraySize = uxTaskGetSystemState(statusArray, arraySize, &totalRunTime);
    SramFree(g_taskStatusArray);
    g_taskStatusArray = statusArray;
    g_taskStatusCount = arraySize;
    FreeRTOSRunTimeTicksBak = (uint32_t)totalRunTime;
}

uint32_t GetRunTimeCounter(void)
{
    if (osKernelGetState() == osKernelRunning) {
        FreeRTOSRunTimeTicks = osKernelGetTickCount();
    }

    return FreeRTOSRunTimeTicks;
}

void ConfigureTimerForRunTimeStats(void)
{
    FreeRTOSRunTimeTicks = 0U;
    FreeRTOSRunTimeTicksBak = 0U;
}

uint32_t GetMicroSecCount(void)
{
    uint32_t milliSecond;
    uint32_t microSecond;
    uint32_t primask = __get_PRIMASK();

    __disable_irq();
    milliSecond = HAL_GetTick();
    microSecond = __HAL_TIM_GET_COUNTER(&htim2);

    if (__HAL_TIM_GET_FLAG(&htim2, TIM_FLAG_UPDATE) != RESET) {
        milliSecond++;
        microSecond = __HAL_TIM_GET_COUNTER(&htim2);
    }

    if (primask == 0U) {
        __enable_irq();
    }

    return milliSecond * 1000U + microSecond;
}

void PrintTasksFireWaterData(void)
{
#if (configUSE_TRACE_FACILITY > 0)
    uint32_t tasksRunTime[MAX_TASK_NUM] = {0U};
    static uint32_t lastTasksRunTime[MAX_TASK_NUM] = {0U};
    configRUN_TIME_COUNTER_TYPE totalRunTime = 0U;
    UBaseType_t arraySize = uxTaskGetNumberOfTasks();
    TaskStatus_t *statusArray;

    statusArray = SramMalloc(arraySize * sizeof(TaskStatus_t));
    if (statusArray == NULL) {
        printf("Failed to allocate task status array.\n");
        return;
    }

    arraySize = uxTaskGetSystemState(statusArray, arraySize, &totalRunTime);
    (void)totalRunTime;

    for (UBaseType_t i = 0; i < arraySize; i++) {
        UBaseType_t taskNumber = statusArray[i].xTaskNumber;

        if (taskNumber < MAX_TASK_NUM) {
            tasksRunTime[taskNumber] = (uint32_t)statusArray[i].ulRunTimeCounter -
                                       lastTasksRunTime[taskNumber];
            if (tasksRunTime[taskNumber] > TASKS_FIRE_WATER_TICK) {
                tasksRunTime[taskNumber] = TASKS_FIRE_WATER_TICK;
            }
            lastTasksRunTime[taskNumber] = (uint32_t)statusArray[i].ulRunTimeCounter;
        }
    }

    printf("tasks:");
    UBaseType_t endTaskId = arraySize + START_TASK_ID;
    if (endTaskId > MAX_TASK_NUM) {
        endTaskId = MAX_TASK_NUM;
    }
    for (UBaseType_t i = START_TASK_ID; i < endTaskId; i++) {
        if (i == START_TASK_ID) {
            printf("%lu", (unsigned long)(TASKS_FIRE_WATER_TICK - tasksRunTime[i]));
        } else {
            printf(",%lu", (unsigned long)tasksRunTime[i]);
        }
    }
    printf("\n");

    SramFree(statusArray);
#else
    printf(" Need to set configUSE_TRACE_FACILITY to 1.\n");
#endif
}
