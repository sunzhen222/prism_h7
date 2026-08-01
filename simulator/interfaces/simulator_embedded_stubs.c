#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "SDL2/SDL.h"
#include "background_task.h"
#include "command_lora_chat.h"
#include "drv_flash.h"
#include "drv_lcd.h"
#include "hardware_version.h"
#include "lora.h"
#include "lvgl.h"
#include "mqtt.h"
#include "software_version.h"
#include "test_cmd.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_msg.h"
#include "wifi_connect.h"
#include "wifi_search.h"

#ifndef SIMULATOR
#include "stm32h7xx_hal.h"
#else
#include "simulator_hal.h"
#endif


#ifndef SIMULATOR_FLASH_FILE
#define SIMULATOR_FLASH_FILE "simulator_flash.bin"
#endif

#define SIMULATOR_FLASH_ERASE_VALUE 0xff

typedef struct {
    BackgroundAsyncFunc_t function;
    void *inputData;
    uint32_t inputDataLength;
    uint32_t delay;
} SimulatorAsync_t;

static uint32_t g_lcdBrightness = 100;
static bool g_wifiConnected;
static bool g_mqttConnected;
static char g_wifiSsid[32];

static bool EnsureFlashFile(void);
static bool FlashFill(uint32_t offset, size_t length, uint8_t value);
static void CopyString(char *destination, size_t destinationSize,
                       const char *source);
static int AsyncThread(void *argument);

void ShowAssert(const char *file, uint32_t line)
{
    fprintf(stderr, "assert: %s:%lu\n", file, (unsigned long)line);
    abort();
}

void *SramMallocTrack(size_t size, const char *file, int line,
                      const char *function)
{
    void *memory;

    memory = malloc(size);
    if (memory == NULL) {
        ShowAssert(file, (uint32_t)line);
    }
    LV_UNUSED(function);
    return memory;
}

void SramFreeTrack(void *memory, const char *file, int line,
                   const char *function)
{
    LV_UNUSED(file);
    LV_UNUSED(line);
    LV_UNUSED(function);
    free(memory);
}

void *SramReallocTrack(void *memory, size_t size, const char *file, int line,
                       const char *function)
{
    void *newMemory;

    newMemory = realloc(memory, size);
    if (newMemory == NULL) {
        ShowAssert(file, (uint32_t)line);
    }
    LV_UNUSED(function);
    return newMemory;
}

void *SramMalloc(size_t size)
{
    return SramMallocTrack(size, __FILE__, __LINE__, __func__);
}

void SramFree(void *memory)
{
    SramFreeTrack(memory, __FILE__, __LINE__, __func__);
}

void *SramRealloc(void *memory, size_t size)
{
    return SramReallocTrack(memory, size, __FILE__, __LINE__, __func__);
}

void *ExtMallocTrack(size_t size, const char *file, int line,
                     const char *function)
{
    return SramMallocTrack(size, file, line, function);
}

void ExtFreeTrack(void *memory, const char *file, int line,
                  const char *function)
{
    SramFreeTrack(memory, file, line, function);
}

void *ExtReallocTrack(void *memory, size_t size, const char *file, int line,
                      const char *function)
{
    return SramReallocTrack(memory, size, file, line, function);
}

void *ExtMalloc(size_t size)
{
    return SramMalloc(size);
}

void ExtFree(void *memory)
{
    SramFree(memory);
}

void *ExtRealloc(void *memory, size_t size)
{
    return SramRealloc(memory, size);
}

void PrintHeapInfo(void)
{
}

void RegisterTestCmd(const char *command, TestCmdFunc_t function)
{
    LV_UNUSED(command);
    LV_UNUSED(function);
}

bool CompareAndRunTestCmd(const char *input)
{
    LV_UNUSED(input);
    return false;
}

void FlashInit(void)
{
    bool ready;

    ready = EnsureFlashFile();
    ASSERT(ready);
}

bool FlashRead(uint32_t offset, void *data, size_t length)
{
    FILE *file;
    bool ready;
    int seekResult;
    size_t readLength;

    if ((data == NULL) || (offset > FLASH_SIZE_BYTES) ||
            (length > FLASH_SIZE_BYTES - offset)) {
        return false;
    }
    ready = EnsureFlashFile();
    if (!ready) {
        return false;
    }
    file = fopen(SIMULATOR_FLASH_FILE, "rb");
    if (file == NULL) {
        return false;
    }
    seekResult = fseek(file, (long)offset, SEEK_SET);
    if (seekResult != 0) {
        fclose(file);
        return false;
    }
    readLength = fread(data, 1, length, file);
    fclose(file);
    return readLength == length;
}

bool FlashEraseSector(uint32_t offset)
{
    uint32_t sectorOffset;

    sectorOffset = offset - (offset % FLASH_SECTOR_BYTES);
    return FlashFill(sectorOffset, FLASH_SECTOR_BYTES,
                     SIMULATOR_FLASH_ERASE_VALUE);
}

bool FlashProgram(uint32_t offset, const void *data, size_t length)
{
    FILE *file;
    uint8_t *programData;
    const uint8_t *source = data;
    bool readResult;
    int seekResult;
    size_t writeLength;

    if ((data == NULL) || (offset > FLASH_SIZE_BYTES) ||
            (length > FLASH_SIZE_BYTES - offset)) {
        return false;
    }
    programData = malloc(length);
    if (programData == NULL) {
        return false;
    }
    readResult = FlashRead(offset, programData, length);
    if (!readResult) {
        free(programData);
        return false;
    }
    for (size_t index = 0; index < length; index++) {
        programData[index] &= source[index];
    }
    file = fopen(SIMULATOR_FLASH_FILE, "r+b");
    if (file == NULL) {
        free(programData);
        return false;
    }
    seekResult = fseek(file, (long)offset, SEEK_SET);
    if (seekResult != 0) {
        fclose(file);
        free(programData);
        return false;
    }
    writeLength = fwrite(programData, 1, length, file);
    fclose(file);
    free(programData);
    return writeLength == length;
}

uint32_t FlashJedecId(void)
{
    return 0xef4018;
}

void SetLcdBackLight(uint32_t brightness)
{
    g_lcdBrightness = brightness;
}

bool LcdIsOpen(void)
{
    return g_lcdBrightness > 0;
}

void NVIC_SystemReset(void)
{
    printf("simulator: system reset requested\n");
}

uint32_t HAL_GetUIDw0(void)
{
    return 0x50524953;
}

uint32_t HAL_GetUIDw1(void)
{
    return 0x4d5f4837;
}

uint32_t HAL_GetUIDw2(void)
{
    return 0x00000001;
}

uint32_t GetHardwareVersion(void)
{
    return 0;
}

const char *GetHardwareVersionString(void)
{
    return "simulator";
}

const char *GetSoftwareVersionString(void)
{
    return "simulator";
}

const char *GetBuildTime(void)
{
    return __DATE__ " " __TIME__;
}

uint8_t LoraSettings(void)
{
    return 0;
}

const char *LoraGetWirelessStatus(void)
{
    return "simulator";
}

bool LoraTxBusy(void)
{
    return false;
}

void SendLoraChat(const char *username, const char *text,
                  uint32_t avatarColor)
{
    printf("simulator: lora chat name=%s color=%06lx text=%s\n",
           username == NULL ? "" : username,
           (unsigned long)(avatarColor & 0xffffff),
           text == NULL ? "" : text);
}

uint32_t SearchWifi(WifiItem_t *wifiListHead)
{
    WifiItem_t *secondItem;

    if (wifiListHead == NULL) {
        return 0;
    }
    memset(wifiListHead, 0, sizeof(*wifiListHead));
    CopyString(wifiListHead->ssid, sizeof(wifiListHead->ssid), "prism lab");
    wifiListHead->ch = 6;
    wifiListHead->security = WIFI_SECURITY_WPA2;
    wifiListHead->rssi = -42;

    secondItem = SRAM_MALLOC(sizeof(*secondItem));
    memset(secondItem, 0, sizeof(*secondItem));
    CopyString(secondItem->ssid, sizeof(secondItem->ssid), "simulator open");
    secondItem->ch = 11;
    secondItem->security = WIFI_SECURITY_OPEN;
    secondItem->rssi = -66;
    wifiListHead->next = secondItem;
    return 2;
}

void FreeWifiList(WifiItem_t *wifiListHead)
{
    WifiItem_t *item;

    if (wifiListHead == NULL) {
        return;
    }
    item = wifiListHead->next;
    wifiListHead->next = NULL;
    while (item != NULL) {
        WifiItem_t *nextItem = item->next;

        SRAM_FREE(item);
        item = nextItem;
    }
}

const char *WifiSecurityToString(WifiSecurityType security)
{
    switch (security) {
    case WIFI_SECURITY_OPEN:
        return "open";
    case WIFI_SECURITY_WEP:
        return "wep";
    case WIFI_SECURITY_WPA:
        return "wpa";
    case WIFI_SECURITY_WPA2:
        return "wpa2";
    default:
        return "unknown";
    }
}

bool ConnectWifi(const char *ssid, const char *password)
{
    LV_UNUSED(password);
    CopyString(g_wifiSsid, sizeof(g_wifiSsid), ssid);
    g_wifiConnected = true;
    return true;
}

bool GetWifiConnectInfo(WifiConnectInfo_t *info)
{
    if (info == NULL) {
        return false;
    }
    memset(info, 0, sizeof(*info));
    CopyString(info->ssid, sizeof(info->ssid), g_wifiSsid);
    info->security = WIFI_SECURITY_WPA2;
    info->connected = g_wifiConnected;
    return true;
}

bool GetWifiRssi(int8_t *rssi)
{
    if (rssi != NULL) {
        *rssi = -48;
    }
    return true;
}

bool SetWifiAutoConnect(bool enable)
{
    LV_UNUSED(enable);
    return true;
}

bool DisconnectWifi(void)
{
    g_wifiConnected = false;
    g_wifiSsid[0] = '\0';
    return true;
}

int32_t ConnectMqtt(void)
{
    g_mqttConnected = true;
    return MQTT_CONNECT_OK;
}

bool IsMqttConnected(void)
{
    return g_mqttConnected;
}

bool DisconnectMqtt(void)
{
    g_mqttConnected = false;
    return true;
}

bool PublishMqtt(const char *topic, uint8_t qos, bool retained,
                 const char *payload)
{
    printf("simulator: mqtt publish topic=%s qos=%u retained=%u payload=%s\n",
           topic == NULL ? "" : topic, qos, retained ? 1 : 0,
           payload == NULL ? "" : payload);
    return true;
}

void GetMqttSenderId(char *buffer, size_t bufferSize)
{
    CopyString(buffer, bufferSize, "sim00001");
}

void BuildMqttAuthString(char *buffer, size_t bufferSize)
{
    CopyString(buffer, bufferSize, "simulator");
}

void CreateBackgroundTask(void)
{
}

bool InBackgroundTask(void)
{
    return true;
}

bool SendBackgroundMp3Play(const char *path)
{
    LV_UNUSED(path);
    return true;
}

void BackgroundMp3Pause(void)
{
}

void BackgroundMp3Resume(void)
{
}

void BackgroundMp3Stop(void)
{
}

void AsyncExecute(BackgroundAsyncFunc_t function, const void *inputData,
                  uint32_t inputDataLength, uint32_t delay)
{
    SimulatorAsync_t *async;
    SDL_Thread *thread;

    if (function == NULL) {
        return;
    }
    async = malloc(sizeof(*async));
    ASSERT(async != NULL);
    memset(async, 0, sizeof(*async));
    async->function = function;
    async->inputDataLength = inputDataLength;
    async->delay = delay;
    if ((inputData != NULL) && (inputDataLength > 0)) {
        async->inputData = malloc(inputDataLength);
        ASSERT(async->inputData != NULL);
        memcpy(async->inputData, inputData, inputDataLength);
    }
    thread = SDL_CreateThread(AsyncThread, "background_async", async);
    ASSERT(thread != NULL);
    SDL_DetachThread(thread);
}

uint32_t PubValueMsg(uint32_t messageId, uint32_t value)
{
    printf("simulator: message id=%lu value=%lu\n",
           (unsigned long)messageId, (unsigned long)value);
    return 0;
}

static bool EnsureFlashFile(void)
{
    FILE *file;
    long fileSize;
    int seekResult;

    file = fopen(SIMULATOR_FLASH_FILE, "r+b");
    if (file == NULL) {
        file = fopen(SIMULATOR_FLASH_FILE, "w+b");
        if (file == NULL) {
            return false;
        }
    }
    seekResult = fseek(file, 0, SEEK_END);
    if (seekResult != 0) {
        fclose(file);
        return false;
    }
    fileSize = ftell(file);
    if (fileSize < 0) {
        fclose(file);
        return false;
    }
    if ((uint32_t)fileSize < FLASH_SIZE_BYTES) {
        uint8_t buffer[4096];

        memset(buffer, SIMULATOR_FLASH_ERASE_VALUE, sizeof(buffer));
        while ((uint32_t)fileSize < FLASH_SIZE_BYTES) {
            size_t remaining = FLASH_SIZE_BYTES - (uint32_t)fileSize;
            size_t writeSize = remaining > sizeof(buffer) ?
                               sizeof(buffer) : remaining;
            size_t writeLength;

            writeLength = fwrite(buffer, 1, writeSize, file);
            if (writeLength != writeSize) {
                fclose(file);
                return false;
            }
            fileSize += (long)writeSize;
        }
    }
    fclose(file);
    return true;
}

static bool FlashFill(uint32_t offset, size_t length, uint8_t value)
{
    FILE *file;
    uint8_t buffer[256];
    bool ready;
    int seekResult;

    if ((offset > FLASH_SIZE_BYTES) ||
            (length > FLASH_SIZE_BYTES - offset)) {
        return false;
    }
    ready = EnsureFlashFile();
    if (!ready) {
        return false;
    }
    file = fopen(SIMULATOR_FLASH_FILE, "r+b");
    if (file == NULL) {
        return false;
    }
    seekResult = fseek(file, (long)offset, SEEK_SET);
    if (seekResult != 0) {
        fclose(file);
        return false;
    }
    memset(buffer, value, sizeof(buffer));
    while (length > 0) {
        size_t writeSize = length > sizeof(buffer) ? sizeof(buffer) : length;
        size_t writeLength;

        writeLength = fwrite(buffer, 1, writeSize, file);
        if (writeLength != writeSize) {
            fclose(file);
            return false;
        }
        length -= writeSize;
    }
    fclose(file);
    return true;
}

static void CopyString(char *destination, size_t destinationSize,
                       const char *source)
{
    if (destinationSize == 0) {
        return;
    }
    snprintf(destination, destinationSize, "%s",
             source == NULL ? "" : source);
}

static int AsyncThread(void *argument)
{
    SimulatorAsync_t *async = argument;

    if (async->delay > 0) {
        SDL_Delay(async->delay);
    }
    async->function(async->inputData, async->inputDataLength);
    free(async->inputData);
    free(async);
    return 0;
}
