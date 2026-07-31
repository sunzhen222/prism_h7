#include "device_settings.h"
#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "drv_flash.h"
#include "user_assert.h"
#include "user_memory.h"
#include "cJSON.h"
#include "user_utils.h"
#include "test_cmd.h"
#include "flash_map.h"
#include "lora.h"


#define VERSION_MAX_LENGTH                  32

#define KEY_VERSION                         "version"

#define KEY_BRIGHTNESS                      "brightness"
#define KEY_VOLUME                          "volume"
#define KEY_LORA_CHAT_AVATAR_COLOR          "lora_chat_avatar_color"
#define KEY_LORA_CHAT_USERNAME              "lora_chat_username"
#define KEY_LORA_CHAT_SHOW_RSSI             "lora_chat_show_rssi"
#define KEY_MQTT_CHAT_AVATAR_COLOR          "mqtt_chat_avatar_color"
#define KEY_MQTT_CHAT_USERNAME              "mqtt_chat_username"
#define KEY_LORA_FREQ                       "lora_freq"
#define KEY_DEVICE_ID                       "device_id"
#define KEY_LORA_NET_ID                     "lora_net_id"
#define KEY_LORA_SECRET_KEY                 "lora_secret_key"
#define KEY_LORA_SPREADING_FACTOR           "lora_sf"
#define KEY_LORA_BANDWIDTH                  "lora_bw"
#define KEY_MQTT_BROKER_HOST                "mqtt_broker_host"
#define KEY_MQTT_BROKER_PORT                "mqtt_broker_port"
#define KEY_MQTT_TLS_MODE                   "mqtt_tls_mode"
#define KEY_MQTT_SUBSCRIBE_TOPIC            "mqtt_subscribe_topic"
#define KEY_MQTT_SUBSCRIBE_QOS              "mqtt_subscribe_qos"
#define KEY_MQTT_PUBLISH_TIMEOUT_MS         "mqtt_publish_timeout_ms"
#define KEY_LOCK_SCREEN_TIME                "lock_screen_time"
#define KEY_TOUCH_WAKEUP_ENABLED            "touch_wakeup_enabled"
#define KEY_THEME                           "theme"
#define KEY_SOUND_METER_CALIBRATION         "sound_meter_calibration"

#define DEFAULT_BRIGHTNESS                  100
#define DEFAULT_VOLUME                      70
#define DEFAULT_LORA_CHAT_AVATAR_COLOR      0x2FB35A
#define DEFAULT_LORA_CHAT_USERNAME          "CipherMan"
#define DEFAULT_LORA_CHAT_SHOW_RSSI         true
#define DEFAULT_MQTT_CHAT_AVATAR_COLOR      0x2FB35A
#define DEFAULT_MQTT_CHAT_USERNAME          "CipherMan"
#define DEFAULT_LORA_FREQ                   434000000
#define DEFAULT_DEVICE_ID                   1
#define DEFAULT_LORA_NET_ID                 0
#define DEFAULT_LORA_SECRET_KEY             "default_lora_secret_key"
#define DEFAULT_LORA_SPREADING_FACTOR       LLCC68_LORA_DEFAULT_SF
#define DEFAULT_LORA_BANDWIDTH              LLCC68_LORA_DEFAULT_BANDWIDTH
#define DEFAULT_MQTT_BROKER_HOST            "t1bf11cf.ala.cn-shenzhen.emqxsl.cn"
#define DEFAULT_MQTT_BROKER_PORT            8883
#define DEFAULT_MQTT_TLS_MODE               2
#define DEFAULT_MQTT_SUBSCRIBE_TOPIC        "testtopic/chat"
#define DEFAULT_MQTT_SUBSCRIBE_QOS          0
#define DEFAULT_MQTT_PUBLISH_TIMEOUT_MS     5000
#define DEFAULT_LOCK_SCREEN_TIME            60
#define DEFAULT_TOUCH_WAKEUP_ENABLED        true
#define DEFAULT_THEME                       DEVICE_THEME_AURORA_GLASS
#define DEFAULT_SOUND_METER_CALIBRATION     0

typedef struct {
    uint32_t brightness;
    uint32_t volume;
    uint32_t loraChatAvatarColor;
    char loraChatUsername[32];
    bool loraChatShowRssi;
    uint32_t mqttChatAvatarColor;
    char mqttChatUsername[32];
    uint32_t loraFreq;
    uint32_t deviceId;
    uint32_t loraNetId;
    char loraSecretKey[96];
    uint32_t loraSpreadingFactor;
    uint32_t loraBandwidth;
    char mqttBrokerHost[64];
    uint32_t mqttBrokerPort;
    uint32_t mqttTlsMode;
    char mqttSubscribeTopic[64];
    uint32_t mqttSubscribeQos;
    uint32_t mqttPublishTimeoutMs;
    uint32_t lockScreenTime;
    bool touchWakeupEnabled;
    DeviceTheme_t theme;
    int32_t soundMeterCalibration;
} DeviceSettings_t;

static void SaveDeviceSettingsSync(void);
static bool GetDeviceSettingsFromJsonString(const char *string);
static char *GetJsonStringFromDeviceSettings(void);
static void SetDefaultDeviceSettings(void);
static void CopyStringValue(char *dst, size_t dstSize, const char *src);

static const char g_deviceSettingsVersion[] = "0.0.4";
static DeviceSettings_t g_deviceSettings;

void DeviceSettingsInit(void)
{
    cJSON_Hooks hooks = {
        .malloc_fn = SramMalloc,
        .free_fn = SramFree,
    };
    uint32_t size;
    bool needRegenerate = false;
    char *jsonString = NULL;

    cJSON_InitHooks(&hooks);
    ASSERT(FlashRead(FLASH_ADDR_DEVICE_SETTINGS, &size, sizeof(size)));
    printf("device settings size=%lu\n", size);
    do {
        if (size >= FLASH_SIZE_DEVICE_SETTINGS - 4) {
            needRegenerate = true;
            printf("device settings size err,%lu\n", size);
            break;
        }
        jsonString = SRAM_MALLOC(size + 1);
        ASSERT(FlashRead(FLASH_ADDR_DEVICE_SETTINGS + 4, jsonString, size));
        jsonString[size] = 0;
        if (GetDeviceSettingsFromJsonString(jsonString) == false) {
            printf("get device settings from json string false, need regenerate\n");
            printf("err json string=%s\n", jsonString);
            needRegenerate = true;
        }
        SRAM_FREE(jsonString);
    } while (0);

    if (needRegenerate) {
        printf("regenerate settings\n");
        SetDefaultDeviceSettings();
        SaveDeviceSettingsSync();
    }
    PrintDeviceSettings();
    RegisterTestCmd("device_settings:", DeviceSettingsTest);
}

uint32_t DeviceSettingsGetBrightness(void)
{
    return g_deviceSettings.brightness;
}

void DeviceSettingsSetBrightness(uint32_t brightness)
{
    g_deviceSettings.brightness = brightness;
}

uint32_t DeviceSettingsGetVolume(void)
{
    return g_deviceSettings.volume;
}

void DeviceSettingsSetVolume(uint32_t volume)
{
    if (volume > 100) {
        volume = 100;
    }
    g_deviceSettings.volume = volume;
}

uint32_t DeviceSettingsGetLoraChatAvatarColor(void)
{
    return g_deviceSettings.loraChatAvatarColor;
}

void DeviceSettingsSetLoraChatAvatarColor(uint32_t color)
{
    g_deviceSettings.loraChatAvatarColor = color;
}

const char *DeviceSettingsGetLoraChatUsername(void)
{
    return g_deviceSettings.loraChatUsername;
}

void DeviceSettingsSetLoraChatUsername(const char *username)
{
    if (username == NULL) {
        return;
    }

    strncpy(g_deviceSettings.loraChatUsername, username, sizeof(g_deviceSettings.loraChatUsername) - 1);
    g_deviceSettings.loraChatUsername[sizeof(g_deviceSettings.loraChatUsername) - 1] = '\0';
}

bool DeviceSettingsGetLoraChatShowRssi(void)
{
    return g_deviceSettings.loraChatShowRssi;
}

void DeviceSettingsSetLoraChatShowRssi(bool enabled)
{
    g_deviceSettings.loraChatShowRssi = enabled;
}

uint32_t DeviceSettingsGetMqttChatAvatarColor(void)
{
    return g_deviceSettings.mqttChatAvatarColor;
}

void DeviceSettingsSetMqttChatAvatarColor(uint32_t color)
{
    g_deviceSettings.mqttChatAvatarColor = color;
}

const char *DeviceSettingsGetMqttChatUsername(void)
{
    return g_deviceSettings.mqttChatUsername;
}

void DeviceSettingsSetMqttChatUsername(const char *username)
{
    CopyStringValue(g_deviceSettings.mqttChatUsername, sizeof(g_deviceSettings.mqttChatUsername), username);
}

uint32_t DeviceSettingsGetLoraFreq(void)
{
    return g_deviceSettings.loraFreq;
}

void DeviceSettingsSetLoraFreq(uint32_t freq)
{
    g_deviceSettings.loraFreq = freq;
}

uint32_t DeviceSettingsGetDeviceId(void)
{
    return g_deviceSettings.deviceId;
}

void DeviceSettingsSetDeviceId(uint32_t id)
{
    g_deviceSettings.deviceId = id;
}

uint32_t DeviceSettingsGetLoraNetId(void)
{
    return g_deviceSettings.loraNetId;
}

void DeviceSettingsSetLoraNetId(uint32_t id)
{
    g_deviceSettings.loraNetId = id;
}

const char *DeviceSettingsGetLoraSecretKey(void)
{
    return g_deviceSettings.loraSecretKey;
}

void DeviceSettingsSetLoraSecretKey(const char *secretKey)
{
    if (secretKey == NULL) {
        return;
    }
    strncpy(g_deviceSettings.loraSecretKey, secretKey, sizeof(g_deviceSettings.loraSecretKey) - 1);
    g_deviceSettings.loraSecretKey[sizeof(g_deviceSettings.loraSecretKey) - 1] = '\0';
}

uint32_t DeviceSettingsGetLoraSpreadingFactor(void)
{
    return g_deviceSettings.loraSpreadingFactor;
}

void DeviceSettingsSetLoraSpreadingFactor(uint32_t sf)
{
    g_deviceSettings.loraSpreadingFactor = sf;
}

uint32_t DeviceSettingsGetLoraBandwidth(void)
{
    return g_deviceSettings.loraBandwidth;
}

void DeviceSettingsSetLoraBandwidth(uint32_t bw)
{
    g_deviceSettings.loraBandwidth = bw;
}

const char *DeviceSettingsGetMqttBrokerHost(void)
{
    return g_deviceSettings.mqttBrokerHost;
}

void DeviceSettingsSetMqttBrokerHost(const char *host)
{
    CopyStringValue(g_deviceSettings.mqttBrokerHost, sizeof(g_deviceSettings.mqttBrokerHost), host);
}

uint32_t DeviceSettingsGetMqttBrokerPort(void)
{
    return g_deviceSettings.mqttBrokerPort;
}

void DeviceSettingsSetMqttBrokerPort(uint32_t port)
{
    g_deviceSettings.mqttBrokerPort = port;
}

uint32_t DeviceSettingsGetMqttTlsMode(void)
{
    return g_deviceSettings.mqttTlsMode;
}

void DeviceSettingsSetMqttTlsMode(uint32_t tlsMode)
{
    g_deviceSettings.mqttTlsMode = tlsMode;
}

const char *DeviceSettingsGetMqttSubscribeTopic(void)
{
    return g_deviceSettings.mqttSubscribeTopic;
}

void DeviceSettingsSetMqttSubscribeTopic(const char *topic)
{
    CopyStringValue(g_deviceSettings.mqttSubscribeTopic, sizeof(g_deviceSettings.mqttSubscribeTopic), topic);
}

uint32_t DeviceSettingsGetMqttSubscribeQos(void)
{
    return g_deviceSettings.mqttSubscribeQos;
}

void DeviceSettingsSetMqttSubscribeQos(uint32_t qos)
{
    g_deviceSettings.mqttSubscribeQos = qos;
}

uint32_t DeviceSettingsGetMqttPublishTimeoutMs(void)
{
    return g_deviceSettings.mqttPublishTimeoutMs;
}

void DeviceSettingsSetMqttPublishTimeoutMs(uint32_t timeoutMs)
{
    g_deviceSettings.mqttPublishTimeoutMs = timeoutMs;
}

uint32_t DeviceSettingsGetLockScreenTime(void)
{
    return g_deviceSettings.lockScreenTime;
}

void DeviceSettingsSetLockScreenTime(uint32_t lockScreenTime)
{
    g_deviceSettings.lockScreenTime = lockScreenTime;
}

bool DeviceSettingsGetTouchWakeupEnabled(void)
{
    return g_deviceSettings.touchWakeupEnabled;
}

void DeviceSettingsSetTouchWakeupEnabled(bool enabled)
{
    g_deviceSettings.touchWakeupEnabled = enabled;
}

DeviceTheme_t DeviceSettingsGetTheme(void)
{
    return g_deviceSettings.theme;
}

void DeviceSettingsSetTheme(DeviceTheme_t theme)
{
    if (theme >= DEVICE_THEME_COUNT) {
        return;
    }

    g_deviceSettings.theme = theme;
}

int32_t DeviceSettingsGetSoundMeterCalibration(void)
{
    return g_deviceSettings.soundMeterCalibration;
}

void DeviceSettingsSetSoundMeterCalibration(int32_t calibration)
{
    if (calibration < -50) {
        calibration = -50;
    }
    if (calibration > 50) {
        calibration = 50;
    }
    g_deviceSettings.soundMeterCalibration = calibration;
}

void SaveDeviceSettings(void)
{
    SaveDeviceSettingsSync();
}

void PrintDeviceSettings(void)
{
}

void DeviceSettingsTest(int argc, char *argv[])
{
    if (argc == 0) {
        printf("device settings test err\n");
        return;
    }
    if (strcmp(argv[0], "save") == 0) {
        SaveDeviceSettings();
    } else if (strcmp(argv[0], "print") == 0) {
        PrintDeviceSettings();
    } else if (strcmp(argv[0], "json") == 0) {
        char *jsonString;
        uint32_t size;
        ASSERT(FlashRead(FLASH_ADDR_DEVICE_SETTINGS, &size, sizeof(size)));
        if (size >= FLASH_SIZE_DEVICE_SETTINGS - 4) {
            printf("device settings size err,%lu\n", size);
            return;
        }
        jsonString = SRAM_MALLOC(size + 1);
        ASSERT(FlashRead(FLASH_ADDR_DEVICE_SETTINGS + 4, jsonString, size));
        jsonString[size] = 0;
        printf("json string=%s\n", jsonString);
        SRAM_FREE(jsonString);
    }
}

static void SaveDeviceSettingsSync(void)
{
    char *jsonString;
    uint32_t size;

    jsonString = GetJsonStringFromDeviceSettings();
    printf("json string=%s\n", jsonString);
    ASSERT(FlashEraseSector(FLASH_ADDR_DEVICE_SETTINGS));
    size = strlen(jsonString);
    ASSERT(size < 4091);
    ASSERT(FlashProgram(FLASH_ADDR_DEVICE_SETTINGS, &size, sizeof(size)));
    ASSERT(FlashProgram(FLASH_ADDR_DEVICE_SETTINGS + 4, jsonString, size + 1));
    SRAM_FREE(jsonString);
}

static bool GetDeviceSettingsFromJsonString(const char *string)
{
    cJSON *rootJson;
    bool ret = true;
    char versionString[VERSION_MAX_LENGTH];

    do {
        rootJson = cJSON_Parse(string);
        if (rootJson == NULL) {
            printf("device settings json parse fail\n");
            ret = false;
            break;
        }
        GetStringValue(rootJson, KEY_VERSION, "", versionString);
        if (strcmp(versionString, g_deviceSettingsVersion) != 0) {
            printf("saved version:%s\n", versionString);
            printf("device settings version:%s\n", g_deviceSettingsVersion);
            ret = false;
            break;
        }
        SetDefaultDeviceSettings();
        g_deviceSettings.brightness = GetIntValue(rootJson, KEY_BRIGHTNESS, DEFAULT_BRIGHTNESS);
        DeviceSettingsSetVolume(GetIntValue(rootJson, KEY_VOLUME, DEFAULT_VOLUME));
        g_deviceSettings.loraChatAvatarColor = GetIntValue(rootJson, KEY_LORA_CHAT_AVATAR_COLOR, DEFAULT_LORA_CHAT_AVATAR_COLOR);
        GetStringValue(rootJson, KEY_LORA_CHAT_USERNAME, DEFAULT_LORA_CHAT_USERNAME, g_deviceSettings.loraChatUsername);
        g_deviceSettings.loraChatShowRssi = GetBoolValue(rootJson, KEY_LORA_CHAT_SHOW_RSSI, DEFAULT_LORA_CHAT_SHOW_RSSI);
        g_deviceSettings.mqttChatAvatarColor = GetIntValue(rootJson, KEY_MQTT_CHAT_AVATAR_COLOR, DEFAULT_MQTT_CHAT_AVATAR_COLOR);
        GetStringValue(rootJson, KEY_MQTT_CHAT_USERNAME, DEFAULT_MQTT_CHAT_USERNAME, g_deviceSettings.mqttChatUsername);
        g_deviceSettings.loraFreq = GetIntValue(rootJson, KEY_LORA_FREQ, DEFAULT_LORA_FREQ);
        g_deviceSettings.deviceId = GetIntValue(rootJson, KEY_DEVICE_ID, DEFAULT_DEVICE_ID);
        g_deviceSettings.loraNetId = GetIntValue(rootJson, KEY_LORA_NET_ID, DEFAULT_LORA_NET_ID);
        GetStringValue(rootJson, KEY_LORA_SECRET_KEY, DEFAULT_LORA_SECRET_KEY, g_deviceSettings.loraSecretKey);
        g_deviceSettings.loraSpreadingFactor = GetIntValue(rootJson, KEY_LORA_SPREADING_FACTOR, DEFAULT_LORA_SPREADING_FACTOR);
        g_deviceSettings.loraBandwidth = GetIntValue(rootJson, KEY_LORA_BANDWIDTH, DEFAULT_LORA_BANDWIDTH);
        GetStringValue(rootJson, KEY_MQTT_BROKER_HOST, DEFAULT_MQTT_BROKER_HOST, g_deviceSettings.mqttBrokerHost);
        g_deviceSettings.mqttBrokerPort = GetIntValue(rootJson, KEY_MQTT_BROKER_PORT, DEFAULT_MQTT_BROKER_PORT);
        g_deviceSettings.mqttTlsMode = GetIntValue(rootJson, KEY_MQTT_TLS_MODE, DEFAULT_MQTT_TLS_MODE);
        GetStringValue(rootJson, KEY_MQTT_SUBSCRIBE_TOPIC, DEFAULT_MQTT_SUBSCRIBE_TOPIC, g_deviceSettings.mqttSubscribeTopic);
        g_deviceSettings.mqttSubscribeQos = GetIntValue(rootJson, KEY_MQTT_SUBSCRIBE_QOS, DEFAULT_MQTT_SUBSCRIBE_QOS);
        g_deviceSettings.mqttPublishTimeoutMs = GetIntValue(rootJson, KEY_MQTT_PUBLISH_TIMEOUT_MS, DEFAULT_MQTT_PUBLISH_TIMEOUT_MS);
        g_deviceSettings.lockScreenTime = GetIntValue(rootJson, KEY_LOCK_SCREEN_TIME, DEFAULT_LOCK_SCREEN_TIME);
        g_deviceSettings.touchWakeupEnabled = GetBoolValue(rootJson, KEY_TOUCH_WAKEUP_ENABLED, DEFAULT_TOUCH_WAKEUP_ENABLED);
        g_deviceSettings.theme = GetIntValue(rootJson, KEY_THEME, DEFAULT_THEME);
        DeviceSettingsSetSoundMeterCalibration(GetIntValue(rootJson, KEY_SOUND_METER_CALIBRATION, DEFAULT_SOUND_METER_CALIBRATION));
        if (g_deviceSettings.theme >= DEVICE_THEME_COUNT) {
            g_deviceSettings.theme = DEFAULT_THEME;
        }
    } while (0);
    cJSON_Delete(rootJson);

    return ret;
}


static char *GetJsonStringFromDeviceSettings(void)
{
    cJSON *rootJson;
    char *retStr;

    rootJson = cJSON_CreateObject();
    cJSON_AddItemToObject(rootJson, KEY_VERSION, cJSON_CreateString(g_deviceSettingsVersion));
    cJSON_AddItemToObject(rootJson, KEY_BRIGHTNESS, cJSON_CreateNumber(g_deviceSettings.brightness));
    cJSON_AddItemToObject(rootJson, KEY_VOLUME, cJSON_CreateNumber(g_deviceSettings.volume));
    cJSON_AddItemToObject(rootJson, KEY_LORA_CHAT_AVATAR_COLOR, cJSON_CreateNumber(g_deviceSettings.loraChatAvatarColor));
    cJSON_AddItemToObject(rootJson, KEY_LORA_CHAT_USERNAME, cJSON_CreateString(g_deviceSettings.loraChatUsername));
    cJSON_AddItemToObject(rootJson, KEY_LORA_CHAT_SHOW_RSSI, cJSON_CreateBool(g_deviceSettings.loraChatShowRssi));
    cJSON_AddItemToObject(rootJson, KEY_MQTT_CHAT_AVATAR_COLOR, cJSON_CreateNumber(g_deviceSettings.mqttChatAvatarColor));
    cJSON_AddItemToObject(rootJson, KEY_MQTT_CHAT_USERNAME, cJSON_CreateString(g_deviceSettings.mqttChatUsername));
    cJSON_AddItemToObject(rootJson, KEY_LORA_FREQ, cJSON_CreateNumber(g_deviceSettings.loraFreq));
    cJSON_AddItemToObject(rootJson, KEY_DEVICE_ID, cJSON_CreateNumber(g_deviceSettings.deviceId));
    cJSON_AddItemToObject(rootJson, KEY_LORA_NET_ID, cJSON_CreateNumber(g_deviceSettings.loraNetId));
    cJSON_AddItemToObject(rootJson, KEY_LORA_SECRET_KEY, cJSON_CreateString(g_deviceSettings.loraSecretKey));
    cJSON_AddItemToObject(rootJson, KEY_LORA_SPREADING_FACTOR, cJSON_CreateNumber(g_deviceSettings.loraSpreadingFactor));
    cJSON_AddItemToObject(rootJson, KEY_LORA_BANDWIDTH, cJSON_CreateNumber(g_deviceSettings.loraBandwidth));
    cJSON_AddItemToObject(rootJson, KEY_MQTT_BROKER_HOST, cJSON_CreateString(g_deviceSettings.mqttBrokerHost));
    cJSON_AddItemToObject(rootJson, KEY_MQTT_BROKER_PORT, cJSON_CreateNumber(g_deviceSettings.mqttBrokerPort));
    cJSON_AddItemToObject(rootJson, KEY_MQTT_TLS_MODE, cJSON_CreateNumber(g_deviceSettings.mqttTlsMode));
    cJSON_AddItemToObject(rootJson, KEY_MQTT_SUBSCRIBE_TOPIC, cJSON_CreateString(g_deviceSettings.mqttSubscribeTopic));
    cJSON_AddItemToObject(rootJson, KEY_MQTT_SUBSCRIBE_QOS, cJSON_CreateNumber(g_deviceSettings.mqttSubscribeQos));
    cJSON_AddItemToObject(rootJson, KEY_MQTT_PUBLISH_TIMEOUT_MS, cJSON_CreateNumber(g_deviceSettings.mqttPublishTimeoutMs));
    cJSON_AddItemToObject(rootJson, KEY_LOCK_SCREEN_TIME, cJSON_CreateNumber(g_deviceSettings.lockScreenTime));
    cJSON_AddItemToObject(rootJson, KEY_TOUCH_WAKEUP_ENABLED, cJSON_CreateBool(g_deviceSettings.touchWakeupEnabled));
    cJSON_AddItemToObject(rootJson, KEY_THEME, cJSON_CreateNumber(g_deviceSettings.theme));
    cJSON_AddItemToObject(rootJson, KEY_SOUND_METER_CALIBRATION, cJSON_CreateNumber(g_deviceSettings.soundMeterCalibration));
    retStr = cJSON_Print(rootJson);
    RemoveFormatChar(retStr);
    cJSON_Delete(rootJson);

    return retStr;
}

static void SetDefaultDeviceSettings(void)
{
    memset(&g_deviceSettings, 0, sizeof(g_deviceSettings));

    g_deviceSettings.brightness = DEFAULT_BRIGHTNESS;
    g_deviceSettings.volume = DEFAULT_VOLUME;
    g_deviceSettings.loraChatAvatarColor = DEFAULT_LORA_CHAT_AVATAR_COLOR;
    CopyStringValue(g_deviceSettings.loraChatUsername, sizeof(g_deviceSettings.loraChatUsername), DEFAULT_LORA_CHAT_USERNAME);
    g_deviceSettings.loraChatShowRssi = DEFAULT_LORA_CHAT_SHOW_RSSI;
    g_deviceSettings.mqttChatAvatarColor = DEFAULT_MQTT_CHAT_AVATAR_COLOR;
    CopyStringValue(g_deviceSettings.mqttChatUsername, sizeof(g_deviceSettings.mqttChatUsername), DEFAULT_MQTT_CHAT_USERNAME);
    g_deviceSettings.loraFreq = DEFAULT_LORA_FREQ;
    g_deviceSettings.deviceId = DEFAULT_DEVICE_ID;
    g_deviceSettings.loraNetId = DEFAULT_LORA_NET_ID;
    CopyStringValue(g_deviceSettings.loraSecretKey, sizeof(g_deviceSettings.loraSecretKey), DEFAULT_LORA_SECRET_KEY);
    g_deviceSettings.loraSpreadingFactor = DEFAULT_LORA_SPREADING_FACTOR;
    g_deviceSettings.loraBandwidth = DEFAULT_LORA_BANDWIDTH;
    CopyStringValue(g_deviceSettings.mqttBrokerHost, sizeof(g_deviceSettings.mqttBrokerHost), DEFAULT_MQTT_BROKER_HOST);
    g_deviceSettings.mqttBrokerPort = DEFAULT_MQTT_BROKER_PORT;
    g_deviceSettings.mqttTlsMode = DEFAULT_MQTT_TLS_MODE;
    CopyStringValue(g_deviceSettings.mqttSubscribeTopic, sizeof(g_deviceSettings.mqttSubscribeTopic), DEFAULT_MQTT_SUBSCRIBE_TOPIC);
    g_deviceSettings.mqttSubscribeQos = DEFAULT_MQTT_SUBSCRIBE_QOS;
    g_deviceSettings.mqttPublishTimeoutMs = DEFAULT_MQTT_PUBLISH_TIMEOUT_MS;
    g_deviceSettings.lockScreenTime = DEFAULT_LOCK_SCREEN_TIME;
    g_deviceSettings.touchWakeupEnabled = DEFAULT_TOUCH_WAKEUP_ENABLED;
    g_deviceSettings.theme = DEFAULT_THEME;
    g_deviceSettings.soundMeterCalibration = DEFAULT_SOUND_METER_CALIBRATION;
}

static void CopyStringValue(char *dst, size_t dstSize, const char *src)
{
    if (dst == NULL || dstSize == 0 || src == NULL) {
        return;
    }

    strncpy(dst, src, dstSize - 1);
    dst[dstSize - 1] = '\0';
}
