#ifndef CMD_TASK_H
#define CMD_TASK_H

#include <stdint.h>

void CreateCmdTask(void);
void TestCmdRcvByte(uint8_t byte);
void TestCmdResetReceiver(void);

#endif
