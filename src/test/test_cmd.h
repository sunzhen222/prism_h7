#ifndef TEST_CMD_H
#define TEST_CMD_H

#include <stdbool.h>

typedef void (*TestCmdFunc_t)(int argc, char *argv[]);

void RegisterTestCmd(const char *cmdString, TestCmdFunc_t func);
bool CompareAndRunTestCmd(const char *inputString);

#endif
