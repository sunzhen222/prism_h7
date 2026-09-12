#include "hardware_self_test.h"

#include <stdio.h>
#include <string.h>
#include "background_task.h"
#include "at_command.h"
#include "cmsis_os2.h"
#include "camera.h"
#include "drv_adc.h"
#include "drv_flash.h"
#include "drv_psram.h"
#include "drv_sd.h"
#include "drv_mic.h"
#include "lora.h"
#include "user_memory.h"

static SelfTestSnapshot_t g_selfTest;
static int32_t RunSelfTestItem(const void *data, uint32_t length);

static void SetResult(SelfTestResult_t *result, SelfTestState_t state)
{
    result->state = state;
    result->reason[0] = '\0';
}

static void CheckPsram(SelfTestResult_t *result)
{
    bool ready = PsramIsReady();
    volatile uint32_t *buffer;
    bool matched = true;
    if (!ready) {
        SetResult(result, SELF_TEST_ERROR);
        return;
    }
    buffer = ExtMalloc(256);
    if (buffer == NULL) {
        SetResult(result, SELF_TEST_UNKNOWN);
        return;
    }
    for (uint32_t pass = 0; pass < 2; pass++) {
        for (uint32_t index = 0; index < 64; index++) {
            uint32_t pattern = 0x5aa55aa5 ^ (index * 0x01010101);
            buffer[index] = pass == 0 ? pattern : ~pattern;
        }
        for (uint32_t index = 0; index < 64; index++) {
            uint32_t pattern = 0x5aa55aa5 ^ (index * 0x01010101);
            uint32_t expected = pass == 0 ? pattern : ~pattern;
            if (buffer[index] != expected) {
                matched = false;
            }
        }
    }
    ExtFree((void *)buffer);
    SetResult(result, matched ? SELF_TEST_PASS : SELF_TEST_ERROR);
}

static void CheckMicrophone(SelfTestResult_t *result)
{
    uint32_t count = MicGetSampleRate() / 10;
    void *allocation;
    int16_t *samples;
    bool captured;
    bool changed = false;
    uint32_t error;
    count = (count + 15) & ~15;
    if (count == 0) {
        SetResult(result, SELF_TEST_UNKNOWN);
        return;
    }
    /* PSRAM is non-cacheable and supports aligned PCM DMA accesses. */
    allocation = ExtMalloc(count * sizeof(int16_t) + 31);
    if (allocation == NULL) {
        SetResult(result, SELF_TEST_UNKNOWN);
        return;
    }
    samples = (int16_t *)(((uintptr_t)allocation + 31) & ~(uintptr_t)31);
    captured = MicCapture(samples, count, 800);
    error = MicGetLastError();
    if (captured) {
        for (uint32_t index = 1; index < count; index++) {
            if (samples[index] != samples[0]) {
                changed = true;
                break;
            }
        }
    }
    ExtFree(allocation);
    if (!captured) {
        SetResult(result, error == 6 ? SELF_TEST_UNKNOWN : SELF_TEST_ERROR);
    } else {
        SetResult(result, changed ? SELF_TEST_PASS : SELF_TEST_ERROR);
    }
}

static void CheckItem(uint32_t index, SelfTestResult_t *result)
{
    int32_t status;
    uint32_t value;
    bool success;
    switch (index) {
    case 0:
        success = AdcReadInputVoltage(&value);
        if (!success) {
            SetResult(result, SELF_TEST_UNKNOWN);
        } else {
            result->state = SELF_TEST_INFO;
            snprintf(result->reason, sizeof(result->reason), "%lu.%03lu v", (unsigned long)(value / 1000), (unsigned long)(value % 1000));
        }
        break;
    case 1:
        value = FlashJedecId();
        SetResult(result, value == 0xef4018 ? SELF_TEST_PASS : SELF_TEST_ERROR);
        break;
    case 2:
        CheckPsram(result);
        break;
    case 3:
        status = LoraCheckConnection();
        SetResult(result, status == 0 ? SELF_TEST_PASS : status == 2 ? SELF_TEST_UNKNOWN : SELF_TEST_ERROR);
        break;
    case 4:
        status = AtCommandCheckConnection();
        SetResult(result, status == 0 ? SELF_TEST_PASS : status == 2 ? SELF_TEST_UNKNOWN : SELF_TEST_ERROR);
        break;
    case 5:
        status = CameraCheckConnection();
        SetResult(result, status == 0 ? SELF_TEST_PASS : status > 0 ? SELF_TEST_UNKNOWN : SELF_TEST_ERROR);
        break;
    case 6:
        CheckMicrophone(result);
        break;
    case 7:
        status = SdCheckConnection();
        SetResult(result, status == 0 ? SELF_TEST_PASS : status == 1 ? SELF_TEST_SKIP : status == 2 ? SELF_TEST_UNKNOWN : SELF_TEST_ERROR);
        break;
    default:
        break;
    }
}

bool HardwareSelfTestStart(void)
{
    uint32_t index = 0;
    int32_t lockState = osKernelLock();
    if (g_selfTest.active) {
        osKernelRestoreLock(lockState);
        return false;
    }
    memset(&g_selfTest, 0, sizeof(g_selfTest));
    g_selfTest.active = true;
    osKernelRestoreLock(lockState);
    AsyncExecute(RunSelfTestItem, &index, sizeof(index), 1);
    return true;
}

void HardwareSelfTestCancel(void)
{
    int32_t lockState = osKernelLock();
    g_selfTest.cancelled = true;
    osKernelRestoreLock(lockState);
}

void HardwareSelfTestGetSnapshot(SelfTestSnapshot_t *snapshot)
{
    int32_t lockState = osKernelLock();
    *snapshot = g_selfTest;
    osKernelRestoreLock(lockState);
}

static int32_t RunSelfTestItem(const void *data, uint32_t length)
{
    uint32_t index;
    SelfTestResult_t result = {0};
    int32_t lockState;
    bool continueRun;
    if ((data == NULL) || (length != sizeof(index))) {
        return -1;
    }
    memcpy(&index, data, sizeof(index));
    lockState = osKernelLock();
    if (g_selfTest.cancelled) {
        g_selfTest.active = false;
        osKernelRestoreLock(lockState);
        return 0;
    }
    g_selfTest.items[index].state = SELF_TEST_RUNNING;
    osKernelRestoreLock(lockState);
    CheckItem(index, &result);
    lockState = osKernelLock();
    g_selfTest.items[index] = result;
    index++;
    continueRun = !g_selfTest.cancelled && (index < SELF_TEST_ITEM_COUNT);
    g_selfTest.active = continueRun;
    osKernelRestoreLock(lockState);
    if (continueRun) {
        AsyncExecute(RunSelfTestItem, &index, sizeof(index), 1);
    }
    return 0;
}
