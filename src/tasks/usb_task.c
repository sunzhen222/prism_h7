#include "usb_task.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "cmsis_os2.h"
#include "crc.h"
#include "ff.h"
#include "ring_buffer.h"
#include "stm32h7xx_hal.h"
#include "test_cmd.h"
#include "usb_device.h"
#include "usbd_cdc_if.h"
#include "usbd_core.h"
#include "user_assert.h"
#include "user_fs.h"
#include "user_memory.h"
#include "user_msg.h"

#define USB_CDC_RING_BUFFER_LEN 1536U
#define USB_CDC_TX_BUFFER_LEN   256U
#define USB_UPDATE_CHECK_DELAY  1000
#define USB_UPDATE_BUFFER_SIZE  1024
#define USB_STORAGE_DISCONNECT_DELAY_MS 20

typedef enum {
    USB_CDC_TX_IDLE = 0,
    USB_CDC_TX_READY,
    USB_CDC_TX_ACTIVE,
} UsbCdcTxState_t;

extern PCD_HandleTypeDef hpcd_USB_OTG_HS;

static void UsbTask(void *argument);
static void UsbTestFunc(int argc, char *argv[]);
static void UsbCdcSendFromRingBuffer(void);
static void UsbCheckUpdateFile(void);
static bool UsbUpdateFileValid(FIL *file);
static bool UsbUpdateFileRead(FIL *file, void *buffer, UINT length);
static bool UsbStorageModeRequest(uint32_t messageId);
static bool UsbEnterLocalStorageMode(void);
static bool UsbExitLocalStorageMode(void);
static void UsbStorageModeRequestComplete(bool result);

extern USBD_HandleTypeDef hUsbDeviceHS;
static osThreadId_t g_usbTaskId;
static osMutexId_t g_usbStorageModeMutex;
static osSemaphoreId_t g_usbStorageModeSemaphore;
static RingBuffer_t g_usbCdcRingBuffer;
static uint8_t *g_usbCdcRingRawBuffer;
static uint8_t *g_usbCdcTxBuffer;
static uint32_t g_usbCdcTxLength;
static volatile UsbCdcTxState_t g_usbCdcTxState = USB_CDC_TX_IDLE;
static bool g_usbUpdateCheckPending;
static uint32_t g_usbStorageWriteTick;
static bool g_usbMscMounted;
static bool g_usbLocalStorageMode;
static bool g_usbStorageModeResult;

void CreateUsbTask(void)
{
    const osThreadAttr_t usbTaskAttributes = {
        .name = "UsbTask",
        .priority = osPriorityNormal,
        .stack_size = 8192U,
    };

    g_usbStorageModeMutex = osMutexNew(NULL);
    g_usbStorageModeSemaphore = osSemaphoreNew(1, 0, NULL);
    ASSERT(g_usbStorageModeMutex != NULL);
    ASSERT(g_usbStorageModeSemaphore != NULL);

    g_usbTaskId = osThreadNew(UsbTask, NULL, &usbTaskAttributes);
    ASSERT(g_usbTaskId != NULL);
}

void SendUsbCdc(const void *data, uint32_t length)
{
    ASSERT(data != NULL);
    if ((g_usbCdcRingRawBuffer == NULL) || (length == 0U)) {
        return;
    }

    __disable_irq();
    (void)RingBufferWrite(&g_usbCdcRingBuffer, data, length);
    __enable_irq();
    (void)PubValueMsg(USB_MSG_SEND_CDC, 0U);
}

void UsbCdcTransmitComplete(void)
{
    g_usbCdcTxState = USB_CDC_TX_IDLE;
    g_usbCdcTxLength = 0U;
    (void)PubValueMsg(USB_MSG_SEND_CDC, 0U);
}

void UsbIrqHandler(void)
{
    NVIC_DisableIRQ(OTG_HS_IRQn);
    if (PubValueMsg(USB_MSG_ISR_HANDLER, 0U) != MSG_SUCCESS) {
        NVIC_EnableIRQ(OTG_HS_IRQn);
    }
}

bool UsbMscStorageMounted(void)
{
    bool ownershipReady;

    if (g_usbMscMounted) {
        return true;
    }

    ownershipReady = FsMscTakeOwnership();
    if (ownershipReady) {
        g_usbMscMounted = true;
    }
    return ownershipReady;
}

bool UsbMscStorageActive(void)
{
    return g_usbMscMounted;
}

bool UsbMscStorageEjected(void)
{
    bool ownershipReady;

    if (!g_usbMscMounted) {
        return FsMcuStorageReady();
    }

    ownershipReady = FsMcuTakeOwnership();
    if (ownershipReady) {
        g_usbMscMounted = false;
    }
    return ownershipReady;
}

void UsbMscStorageDisconnected(void)
{
    bool ownershipReady;

    ownershipReady = UsbMscStorageEjected();
    if (!ownershipReady) {
        printf("usb storage disconnect remount failed\n");
    }
}

bool UsbMscSuspendForLocalStorage(void)
{
    return UsbStorageModeRequest(USB_MSG_STORAGE_LOCAL);
}

bool UsbMscResumeFromLocalStorage(void)
{
    return UsbStorageModeRequest(USB_MSG_STORAGE_MSC);
}

void UsbMscStorageWriteStarted(void)
{
    g_usbUpdateCheckPending = false;
}

void UsbMscStorageWriteCompleted(void)
{
    g_usbStorageWriteTick = HAL_GetTick();
    g_usbUpdateCheckPending = true;
}

void UsbMscStorageSyncCompleted(void)
{
    UsbMscStorageWriteCompleted();
}

static void UsbTask(void *argument)
{
    Message_t message;
    bool storageResult;

    (void)argument;
    RegisterTestCmd("usb:", UsbTestFunc);

    g_usbCdcRingRawBuffer = SRAM_MALLOC(USB_CDC_RING_BUFFER_LEN + 1U);
    g_usbCdcTxBuffer = SRAM_MALLOC(USB_CDC_TX_BUFFER_LEN);
    ASSERT(g_usbCdcRingRawBuffer != NULL);
    ASSERT(g_usbCdcTxBuffer != NULL);
    RingBufferInit(&g_usbCdcRingBuffer, g_usbCdcRingRawBuffer,
                   USB_CDC_RING_BUFFER_LEN + 1U);

    MX_USB_DEVICE_Init();

    while (1) {
        uint32_t timeout;
        osStatus_t status;

        if (g_usbUpdateCheckPending) {
            timeout = 10;
        } else if (g_usbCdcTxState == USB_CDC_TX_READY) {
            timeout = 1;
        } else {
            timeout = 10000;
        }
        status = osMessageQueueGet(g_usbQueue, &message, NULL, timeout);

        if (status == osOK) {
            switch (message.id) {
            case USB_MSG_ISR_HANDLER:
                HAL_PCD_IRQHandler(&hpcd_USB_OTG_HS);
                NVIC_ClearPendingIRQ(OTG_HS_IRQn);
                NVIC_EnableIRQ(OTG_HS_IRQn);
                break;

            case USB_MSG_SEND_CDC:
                UsbCdcSendFromRingBuffer();
                break;

            case USB_MSG_STORAGE_LOCAL:
                storageResult = UsbEnterLocalStorageMode();
                UsbStorageModeRequestComplete(storageResult);
                break;

            case USB_MSG_STORAGE_MSC:
                storageResult = UsbExitLocalStorageMode();
                UsbStorageModeRequestComplete(storageResult);
                break;

            default:
                break;
            }

            if (message.buffer != NULL) {
                SRAM_FREE(message.buffer);
            }
        }

        if (g_usbCdcTxState != USB_CDC_TX_ACTIVE) {
            UsbCdcSendFromRingBuffer();
        }
        UsbCheckUpdateFile();
    }
}

static bool UsbStorageModeRequest(uint32_t messageId)
{
    osStatus_t lockStatus;
    osStatus_t waitStatus;
    uint32_t publishResult;
    bool result = false;

    if ((g_usbStorageModeMutex == NULL) || (g_usbStorageModeSemaphore == NULL)) {
        return false;
    }

    lockStatus = osMutexAcquire(g_usbStorageModeMutex, osWaitForever);
    if (lockStatus != osOK) {
        return false;
    }

    publishResult = PubValueMsg(messageId, 0);
    if (publishResult == MSG_SUCCESS) {
        waitStatus = osSemaphoreAcquire(g_usbStorageModeSemaphore, osWaitForever);
        if (waitStatus == osOK) {
            result = g_usbStorageModeResult;
        }
    }
    osMutexRelease(g_usbStorageModeMutex);
    return result;
}

static bool UsbEnterLocalStorageMode(void)
{
    USBD_StatusTypeDef stopResult;
    USBD_StatusTypeDef restartResult;
    bool ownershipReady;
    bool storageReady;

    if (g_usbLocalStorageMode) {
        storageReady = FsMcuStorageReady();
        return storageReady;
    }

    stopResult = USBD_Stop(&hUsbDeviceHS);
    if (stopResult != USBD_OK) {
        return false;
    }
    osDelay(USB_STORAGE_DISCONNECT_DELAY_MS);
    g_usbCdcTxState = USB_CDC_TX_IDLE;
    g_usbCdcTxLength = 0;

    ownershipReady = UsbMscStorageEjected();
    if (!ownershipReady) {
        restartResult = USBD_Start(&hUsbDeviceHS);
        if (restartResult != USBD_OK) {
            printf("usb storage rollback reconnect failed\n");
        }
        return false;
    }

    g_usbLocalStorageMode = true;
    return true;
}

static bool UsbExitLocalStorageMode(void)
{
    USBD_StatusTypeDef startResult;
    bool ownershipReady;
    bool rollbackReady;

    if (!g_usbLocalStorageMode) {
        return true;
    }

    ownershipReady = UsbMscStorageMounted();
    if (!ownershipReady) {
        return false;
    }

    startResult = USBD_Start(&hUsbDeviceHS);
    if (startResult != USBD_OK) {
        rollbackReady = UsbMscStorageEjected();
        if (!rollbackReady) {
            printf("usb storage rollback remount failed\n");
        }
        return false;
    }

    g_usbLocalStorageMode = false;
    return true;
}

static void UsbStorageModeRequestComplete(bool result)
{
    g_usbStorageModeResult = result;
    osSemaphoreRelease(g_usbStorageModeSemaphore);
}

static void UsbCheckUpdateFile(void)
{
    FIL file;
    FRESULT result;
    FSIZE_t fileSize;
    uint32_t currentTick;
    bool fileValid;
    bool mscActive;
    bool mscSuspended = false;
    bool resumeReady;
    bool storageReady;

    if (!g_usbUpdateCheckPending) {
        return;
    }

    currentTick = HAL_GetTick();
    if ((currentTick - g_usbStorageWriteTick) < USB_UPDATE_CHECK_DELAY) {
        return;
    }
    g_usbUpdateCheckPending = false;

    mscActive = UsbMscStorageActive();
    if (mscActive) {
        mscSuspended = UsbEnterLocalStorageMode();
        if (!mscSuspended) {
            return;
        }
    }

    do {
        storageReady = FsMcuStorageReady();
        if (!storageReady) {
            break;
        }

        result = f_open(&file, "0:update.bin", FA_OPEN_EXISTING | FA_READ);
        if (result != FR_OK) {
            break;
        }

        fileSize = f_size(&file);
        fileValid = UsbUpdateFileValid(&file);
        f_close(&file);
        if (!fileValid) {
            break;
        }

        printf("usb update file detected, size=%lu\n", (unsigned long)fileSize);
        NVIC_SystemReset();
    } while (0);

    if (mscSuspended) {
        resumeReady = UsbExitLocalStorageMode();
        if (!resumeReady) {
            printf("usb storage reconnect failed\n");
        }
    }
}

static bool UsbUpdateFileValid(FIL *file)
{
    cJSON *crcJson;
    cJSON *fileSizeJson;
    cJSON *json = NULL;
    cJSON *markJson;
    uint8_t *buffer;
    FSIZE_t fileLength;
    FSIZE_t fileOffset;
    FSIZE_t payloadOffset;
    uint32_t calculatedCrc;
    uint32_t expectedCrc;
    uint32_t jsonLength;
    uint32_t payloadSize;
    uint32_t readLength;
    uint32_t remaining;
    uint32_t segmentCount = 0;
    FRESULT result;
    int fileMarkCompare;
    int updateMarkCompare;
    bool crcIsNumber;
    bool fileSizeIsNumber;
    bool markIsString;
    bool readOk;
    bool valid = false;

    buffer = SRAM_MALLOC(USB_UPDATE_BUFFER_SIZE);
    if (buffer == NULL) {
        return false;
    }

    fileLength = f_size(file);
    result = f_lseek(file, 0);
    if (result != FR_OK) {
        goto cleanup;
    }

    fileOffset = f_tell(file);
    while (fileOffset < fileLength) {
        readOk = UsbUpdateFileRead(file, &jsonLength, sizeof(jsonLength));
        if (!readOk || (jsonLength == 0) ||
                (jsonLength >= USB_UPDATE_BUFFER_SIZE)) {
            goto cleanup;
        }

        readOk = UsbUpdateFileRead(file, buffer, jsonLength + 1);
        if (!readOk || (buffer[jsonLength] != '\0')) {
            goto cleanup;
        }

        json = cJSON_Parse((char *)buffer);
        if (json == NULL) {
            goto cleanup;
        }
        markJson = cJSON_GetObjectItem(json, "mark");
        fileSizeJson = cJSON_GetObjectItem(json, "fileSize");
        crcJson = cJSON_GetObjectItem(json, "crc32");
        markIsString = cJSON_IsString(markJson);
        fileSizeIsNumber = cJSON_IsNumber(fileSizeJson);
        crcIsNumber = cJSON_IsNumber(crcJson);
        if (!markIsString || !fileSizeIsNumber || !crcIsNumber ||
                (fileSizeJson->valuedouble < 0) ||
                (fileSizeJson->valuedouble > UINT32_MAX) ||
                (crcJson->valuedouble < 0) ||
                (crcJson->valuedouble > UINT32_MAX)) {
            goto cleanup;
        }

        updateMarkCompare = strcmp(markJson->valuestring, "~update!");
        fileMarkCompare = strcmp(markJson->valuestring, "~file!");
        if ((updateMarkCompare != 0) && (fileMarkCompare != 0)) {
            goto cleanup;
        }

        payloadSize = (uint32_t)fileSizeJson->valuedouble;
        expectedCrc = (uint32_t)crcJson->valuedouble;
        cJSON_Delete(json);
        json = NULL;

        payloadOffset = f_tell(file);
        if ((payloadOffset > fileLength) ||
                (payloadSize > (fileLength - payloadOffset))) {
            goto cleanup;
        }

        calculatedCrc = 0;
        remaining = payloadSize;
        while (remaining > 0) {
            readLength = remaining;
            if (readLength > USB_UPDATE_BUFFER_SIZE) {
                readLength = USB_UPDATE_BUFFER_SIZE;
            }

            readOk = UsbUpdateFileRead(file, buffer, readLength);
            if (!readOk) {
                goto cleanup;
            }
            calculatedCrc = crc32_ieee(calculatedCrc, buffer, readLength);
            remaining -= readLength;
        }
        if (calculatedCrc != expectedCrc) {
            goto cleanup;
        }
        segmentCount++;
        fileOffset = f_tell(file);
    }

    valid = (segmentCount > 0) && (fileOffset == fileLength);

cleanup:
    if (json != NULL) {
        cJSON_Delete(json);
    }
    SRAM_FREE(buffer);
    return valid;
}

static bool UsbUpdateFileRead(FIL *file, void *buffer, UINT length)
{
    UINT bytesRead;
    FRESULT result;

    result = f_read(file, buffer, length, &bytesRead);
    return (result == FR_OK) && (bytesRead == length);
}

static void UsbCdcSendFromRingBuffer(void)
{
    uint8_t sendResult;

    if (g_usbLocalStorageMode || (g_usbCdcTxState == USB_CDC_TX_ACTIVE)) {
        return;
    }

    if (g_usbCdcTxState == USB_CDC_TX_IDLE) {
        __disable_irq();
        g_usbCdcTxLength = RingBufferRead(&g_usbCdcRingBuffer,
                                          g_usbCdcTxBuffer,
                                          USB_CDC_TX_BUFFER_LEN);
        __enable_irq();
        if (g_usbCdcTxLength == 0U) {
            return;
        }
        g_usbCdcTxState = USB_CDC_TX_READY;
    }

    sendResult = CDC_Transmit_HS(g_usbCdcTxBuffer,
                                 (uint16_t)g_usbCdcTxLength);
    if (sendResult == USBD_OK) {
        g_usbCdcTxState = USB_CDC_TX_ACTIVE;
    } else if (sendResult != USBD_BUSY) {
        printf("usb cdc send err,%u\n", sendResult);
        g_usbCdcTxLength = 0U;
        g_usbCdcTxState = USB_CDC_TX_IDLE;
    }
}

static void UsbTestFunc(int argc, char *argv[])
{
    if ((argc != 2) || (strcmp(argv[0], "send_str") != 0)) {
        printf("usage: #usb: send_str <text>\n");
        return;
    }
    SendUsbCdc(argv[1], strlen(argv[1]));
}
