#ifndef USB_TASK_H
#define USB_TASK_H

#include <stdint.h>

void CreateUsbTask(void);
void SendUsbCdc(const void *data, uint32_t length);
void UsbCdcTransmitComplete(void);
void UsbIrqHandler(void);
void UsbMscStorageWriteStarted(void);
void UsbMscStorageWriteCompleted(void);
void UsbMscStorageSyncCompleted(void);

#endif
