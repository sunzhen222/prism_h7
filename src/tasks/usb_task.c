#include "usb_task.h"

#include <stdio.h>
#include <string.h>

#include "cmsis_os2.h"
#include "ring_buffer.h"
#include "stm32h7xx_hal.h"
#include "test_cmd.h"
#include "usb_device.h"
#include "usbd_cdc_if.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_msg.h"

#define USB_CDC_RING_BUFFER_LEN 1536U
#define USB_CDC_TX_BUFFER_LEN   256U

typedef enum {
    USB_CDC_TX_IDLE = 0,
    USB_CDC_TX_READY,
    USB_CDC_TX_ACTIVE,
} UsbCdcTxState_t;

extern PCD_HandleTypeDef hpcd_USB_OTG_HS;

static void UsbTask(void *argument);
static void UsbTestFunc(int argc, char *argv[]);
static void UsbCdcSendFromRingBuffer(void);

static osThreadId_t g_usbTaskId;
static RingBuffer_t g_usbCdcRingBuffer;
static uint8_t *g_usbCdcRingRawBuffer;
static uint8_t *g_usbCdcTxBuffer;
static uint32_t g_usbCdcTxLength;
static volatile UsbCdcTxState_t g_usbCdcTxState = USB_CDC_TX_IDLE;

void CreateUsbTask(void)
{
    const osThreadAttr_t usbTaskAttributes = {
        .name = "UsbTask",
        .priority = osPriorityNormal,
        .stack_size = 8192U,
    };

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

static void UsbTask(void *argument)
{
    Message_t message;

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
        uint32_t timeout = (g_usbCdcTxState == USB_CDC_TX_READY) ? 1U : 10000U;
        osStatus_t status = osMessageQueueGet(g_usbQueue, &message, NULL, timeout);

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
    }
}

static void UsbCdcSendFromRingBuffer(void)
{
    uint8_t sendResult;

    if (g_usbCdcTxState == USB_CDC_TX_ACTIVE) {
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
