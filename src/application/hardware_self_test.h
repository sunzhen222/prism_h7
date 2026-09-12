#ifndef HARDWARE_SELF_TEST_H
#define HARDWARE_SELF_TEST_H

#include <stdint.h>
#include <stdbool.h>

#define SELF_TEST_ITEM_COUNT    8

typedef enum {
    SELF_TEST_PENDING,
    SELF_TEST_RUNNING,
    SELF_TEST_PASS,
    SELF_TEST_ERROR,
    SELF_TEST_SKIP,
    SELF_TEST_UNKNOWN,
    SELF_TEST_INFO,
} SelfTestState_t;

typedef struct {
    SelfTestState_t state;
    char reason[100];
} SelfTestResult_t;

typedef struct {
    SelfTestResult_t items[SELF_TEST_ITEM_COUNT];
    bool active;
    bool cancelled;
} SelfTestSnapshot_t;

bool HardwareSelfTestStart(void);
void HardwareSelfTestCancel(void);
void HardwareSelfTestGetSnapshot(SelfTestSnapshot_t *snapshot);

#endif
