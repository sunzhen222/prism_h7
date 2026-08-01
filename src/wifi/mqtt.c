#include "mqtt.h"
#include "at_command.h"
#include "user_assert.h"
#include "stm32h7xx_hal.h"
#include "stdio.h"
#include "string.h"
#include "cmsis_os2.h"
#include "sha256.h"
#include "device_settings.h"

#define MQTT_SENDER_ID_LENGTH        8
#define MQTT_CLIENT_ID_PREFIX        "cipher_node_touch_board_"
#define MQTT_AUTH_PREFIX             "CipherNodeTouch_"

static bool g_mqttConnected = false;

static void BuildMqttSenderId(char *buffer, size_t bufferSize)
{
    uint32_t uid[3];
    uint8_t hash[SHA256_SIZE_BYTES];

    if (buffer == NULL || bufferSize == 0) {
        return;
    }

    uid[0] = HAL_GetUIDw0();
    uid[1] = HAL_GetUIDw1();
    uid[2] = HAL_GetUIDw2();
    sha256(uid, sizeof(uid), hash);

    snprintf(buffer,
             bufferSize,
             "%02X%02X%02X%02X",
             hash[SHA256_SIZE_BYTES - 4],
             hash[SHA256_SIZE_BYTES - 3],
             hash[SHA256_SIZE_BYTES - 2],
             hash[SHA256_SIZE_BYTES - 1]);
}

static void BuildMqttClientId(char *buffer, size_t bufferSize)
{
    char senderId[MQTT_SENDER_ID_LENGTH + 1];

    BuildMqttSenderId(senderId, sizeof(senderId));
    snprintf(buffer, bufferSize, "%s%s", MQTT_CLIENT_ID_PREFIX, senderId);
}

void BuildMqttAuthString(char *buffer, size_t bufferSize)
{
    uint32_t uid0 = HAL_GetUIDw0();
    uint32_t uid1 = HAL_GetUIDw1();
    uint32_t uid2 = HAL_GetUIDw2();

    // Keep UID formatting aligned with about_page, but concatenate without spaces.
    snprintf(buffer, bufferSize, "%s%08lX%08lX%08lX", MQTT_AUTH_PREFIX, uid0, uid1, uid2);
}

bool IsMqttConnected(void)
{
    return g_mqttConnected;
}

void GetMqttSenderId(char *buffer, size_t bufferSize)
{
    BuildMqttSenderId(buffer, bufferSize);
}

int32_t ConnectMqtt(void)
{
    int32_t ret = MQTT_CONNECT_OK;
    char command[AT_COMMAND_MAX_LENGTH];
    char clientId[64];
    char auth[96];

    BuildMqttClientId(clientId, sizeof(clientId));
    BuildMqttAuthString(auth, sizeof(auth));

    AtCommandLock();

    do {
        if (g_mqttConnected) {
            ret = MQTT_CONNECT_OK;
            break;
        }

        snprintf(command, sizeof(command), "AT+MQTT=1,%s", DeviceSettingsGetMqttBrokerHost());
        if (!SendAtCommandWait(command, "OK", "ERROR", 5000)) {
            ret = MQTT_CONNECT_ERR_SET_HOST;
            printf("connect mqtt failed: set broker host, ret=%ld\n", (long)ret);
            break;
        }

        snprintf(command, sizeof(command), "AT+MQTT=2,%lu", (unsigned long)DeviceSettingsGetMqttBrokerPort());
        if (!SendAtCommandWait(command, "OK", "ERROR", 5000)) {
            ret = MQTT_CONNECT_ERR_SET_PORT;
            printf("connect mqtt failed: set broker port, ret=%ld\n", (long)ret);
            break;
        }

        snprintf(command, sizeof(command), "AT+MQTT=3,%lu", (unsigned long)DeviceSettingsGetMqttTlsMode());
        if (!SendAtCommandWait(command, "OK", "ERROR", 5000)) {
            ret = MQTT_CONNECT_ERR_SET_TLS;
            printf("connect mqtt failed: set tls mode, ret=%ld\n", (long)ret);
            break;
        }

        snprintf(command, sizeof(command), "AT+MQTT=4,%s", clientId);
        if (!SendAtCommandWait(command, "OK", "ERROR", 5000)) {
            ret = MQTT_CONNECT_ERR_SET_CLIENT_ID;
            printf("connect mqtt failed: set client id, ret=%ld\n", (long)ret);
            break;
        }

        snprintf(command, sizeof(command), "AT+MQTT=5,%s", auth);
        if (!SendAtCommandWait(command, "OK", "ERROR", 5000)) {
            ret = MQTT_CONNECT_ERR_SET_USERNAME;
            printf("connect mqtt failed: set username, ret=%ld\n", (long)ret);
            break;
        }

        snprintf(command, sizeof(command), "AT+MQTT=6,%s", auth);
        if (!SendAtCommandWait(command, "OK", "ERROR", 5000)) {
            ret = MQTT_CONNECT_ERR_SET_PASSWORD;
            printf("connect mqtt failed: set password, ret=%ld\n", (long)ret);
            break;
        }

        if (!SendAtCommandWait("AT+MQTT", "+EVENT:MQTT_CONNECT", "ERROR", 10000)) {
            ret = MQTT_CONNECT_ERR_CONNECT;
            printf("connect mqtt failed: connect broker, ret=%ld\n", (long)ret);
            break;
        }

        snprintf(command,
                 sizeof(command),
                 "AT+MQTTSUB=%s,%lu",
                 DeviceSettingsGetMqttSubscribeTopic(),
                 (unsigned long)DeviceSettingsGetMqttSubscribeQos());
        if (!SendAtCommandWait(command, "OK", "ERROR", 5000)) {
            ret = MQTT_CONNECT_ERR_SUBSCRIBE;
            printf("connect mqtt failed: subscribe topic, ret=%ld\n", (long)ret);
            break;
        }

        ret = MQTT_CONNECT_OK;
        g_mqttConnected = true;
    } while (0);
    if (ret != MQTT_CONNECT_OK) {
        SendAtCommand("AT+MQTTDISCONN");
        g_mqttConnected = false;
    }
    AtCommandUnlock();
    return ret;
}

bool DisconnectMqtt(void)
{
    bool disconnectOk;

    AtCommandLock();
    disconnectOk = SendAtCommandWait("AT+MQTTDISCONN", "OK", "ERROR", 5000);
    if (disconnectOk) {
        g_mqttConnected = false;
    }
    AtCommandUnlock();

    return disconnectOk;
}

bool PublishMqtt(const char *topic, uint8_t qos, bool retained, const char *payload)
{
    bool publishOk;
    char command[AT_COMMAND_MAX_LENGTH];

    if (topic == NULL || payload == NULL || topic[0] == '\0') {
        return false;
    }
    size_t payloadLength = strlen(payload);

    snprintf(command,
             sizeof(command),
             "AT+MQTTPUBRAW=%s,%u,%u,%u",
             topic,
             qos,
             retained ? 1 : 0,
             payloadLength);

    AtCommandLock();
    ClearReceivedAtCommand();
    SendAtCommand(command);
    osDelay(100);
    publishOk = SendAtCommandWait(payload, "OK", "ERROR", DeviceSettingsGetMqttPublishTimeoutMs());
    AtCommandUnlock();

    return publishOk;
}
