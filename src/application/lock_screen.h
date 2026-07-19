#ifndef LOCK_SCREEN_H
#define LOCK_SCREEN_H

#include <stdbool.h>

void LockScreenInit(void);
void ClearLockScreenTime(void);
void LockScreen(void);
void UnlockScreen(void);
bool IsScreenLocked(void);

#endif
