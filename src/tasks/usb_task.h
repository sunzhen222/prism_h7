#ifndef USB_TASK_H
#define USB_TASK_H

#include <stdbool.h>
#include <stdint.h>

void CreateUsbTask(void);
void SendUsbCdc(const void *data, uint32_t length);
void UsbCdcTransmitComplete(void);
void UsbIrqHandler(void);
bool UsbMscStorageMounted(void);
bool UsbMscStorageActive(void);
bool UsbMscStorageEjected(void);
void UsbMscStorageDisconnected(void);
bool UsbMscSuspendForLocalStorage(void);
bool UsbMscResumeFromLocalStorage(void);
void UsbMscStorageWriteStarted(void);
void UsbMscStorageWriteCompleted(void);
void UsbMscStorageSyncCompleted(void);

#endif
