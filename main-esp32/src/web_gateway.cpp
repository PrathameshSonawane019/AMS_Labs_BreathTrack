#include "web_gateway.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WebSocketsClient.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include <cstdio>
#include <cstring>

#include "main_status.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef BT_WIFI_SSID
#define BT_WIFI_SSID ""
#endif
#ifndef BT_WIFI_PASSWORD
#define BT_WIFI_PASSWORD ""
#endif
#ifndef BT_WEBSOCKET_HOST
#define BT_WEBSOCKET_HOST ""
#endif
#ifndef BT_WEBSOCKET_PORT
#define BT_WEBSOCKET_PORT 8000
#endif

#define BT_WEB_SAMPLE_QUEUE_CAPACITY 512U
#define BT_WEB_COMMAND_QUEUE_CAPACITY 8U
#define BT_WEB_RESULT_QUEUE_CAPACITY 8U
#define BT_WEB_BATCH_MAX_SAMPLES 16U
#define BT_WEB_HEADER_SIZE 16U
#define BT_WEB_RECORD_SIZE 36U
#define BT_WEB_PROTOCOL_VERSION 2U
#define BT_WEB_MESSAGE_SAMPLE_BATCH 1U
#define BT_WEB_STATUS_PERIOD_MS 1000U
#define BT_WEB_WIFI_RETRY_MS 5000U
#define BT_WEB_WIFI_SSID_SIZE 33U
#define BT_WEB_WIFI_PASSWORD_SIZE 65U
#define BT_WEB_HOST_SIZE 64U

typedef struct {
    bt_sensor_sample_t sample;
    uint32_t session_id;
} bt_web_sample_item_t;

typedef struct {
    bt_web_command_kind_t command;
    uint32_t session_id;
    char result[24];
} bt_web_command_result_t;

typedef struct {
    uint8_t controller_state;
    uint8_t required_hub_mask;
    uint8_t online_hub_mask;
    uint8_t configuration_valid_hub_mask;
    uint8_t sensors_online;
    uint32_t session_id;
} bt_web_status_t;

static WebSocketsClient s_web_socket;
static QueueHandle_t s_sample_queue;
static QueueHandle_t s_command_queue;
static QueueHandle_t s_result_queue;
static SemaphoreHandle_t s_config_mutex;
static bool s_web_socket_started;
static volatile bool s_web_socket_connected;
static volatile bool s_configuration_changed;
static uint32_t s_batch_sequence;
static uint32_t s_last_wifi_attempt_ms;
static uint32_t s_last_status_ms;
static portMUX_TYPE s_status_lock = portMUX_INITIALIZER_UNLOCKED;
static bt_web_status_t s_status;
static portMUX_TYPE s_network_lock = portMUX_INITIALIZER_UNLOCKED;
static bt_network_status_t s_network_status;
static char s_wifi_ssid[BT_WEB_WIFI_SSID_SIZE];
static char s_wifi_password[BT_WEB_WIFI_PASSWORD_SIZE];
static char s_websocket_host[BT_WEB_HOST_SIZE];
static uint16_t s_websocket_port = BT_WEBSOCKET_PORT;

static void bt_copy_string(char *destination, size_t capacity,
                           const char *source)
{
    if ((destination == nullptr) || (capacity == 0U)) {
        return;
    }
    if (source == nullptr) {
        destination[0] = '\0';
        return;
    }
    std::strncpy(destination, source, capacity - 1U);
    destination[capacity - 1U] = '\0';
}

static void bt_load_configuration(void)
{
    Preferences preferences;
    String ssid = BT_WIFI_SSID;
    String password = BT_WIFI_PASSWORD;
    String host = BT_WEBSOCKET_HOST;
    uint16_t port = BT_WEBSOCKET_PORT;

    if (preferences.begin("bt-web", true)) {
        ssid = preferences.getString("ssid", ssid);
        password = preferences.getString("password", password);
        host = preferences.getString("host", host);
        port = preferences.getUShort("port", port);
        preferences.end();
    }
    xSemaphoreTake(s_config_mutex, portMAX_DELAY);
    bt_copy_string(s_wifi_ssid, sizeof(s_wifi_ssid), ssid.c_str());
    bt_copy_string(s_wifi_password, sizeof(s_wifi_password), password.c_str());
    bt_copy_string(s_websocket_host, sizeof(s_websocket_host), host.c_str());
    s_websocket_port = (port == 0U) ? BT_WEBSOCKET_PORT : port;
    xSemaphoreGive(s_config_mutex);
}

static bool bt_copy_configuration(char *ssid, char *password, char *host,
                                  uint16_t *port)
{
    bool complete;

    xSemaphoreTake(s_config_mutex, portMAX_DELAY);
    bt_copy_string(ssid, BT_WEB_WIFI_SSID_SIZE, s_wifi_ssid);
    bt_copy_string(password, BT_WEB_WIFI_PASSWORD_SIZE, s_wifi_password);
    bt_copy_string(host, BT_WEB_HOST_SIZE, s_websocket_host);
    *port = s_websocket_port;
    complete = (ssid[0] != '\0') && (host[0] != '\0');
    xSemaphoreGive(s_config_mutex);
    return complete;
}

static void bt_write_u16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = static_cast<uint8_t>(value);
    bytes[1] = static_cast<uint8_t>(value >> 8U);
}

static void bt_write_u32(uint8_t *bytes, uint32_t value)
{
    for (uint8_t index = 0U; index < 4U; ++index) {
        bytes[index] = static_cast<uint8_t>(value >> (8U * index));
    }
}

static void bt_write_u64(uint8_t *bytes, uint64_t value)
{
    for (uint8_t index = 0U; index < 8U; ++index) {
        bytes[index] = static_cast<uint8_t>(value >> (8U * index));
    }
}

static void bt_write_i16(uint8_t *bytes, int16_t value)
{
    bt_write_u16(bytes, static_cast<uint16_t>(value));
}

static const char *bt_command_name(bt_web_command_kind_t command)
{
    if (command == BT_WEB_COMMAND_START) {
        return "start";
    }
    if (command == BT_WEB_COMMAND_STOP) {
        return "stop";
    }
    return "unknown";
}

static const char *bt_state_name(uint8_t state)
{
    static const char *const names[] = {
        "DISCOVERING", "READY", "ARMING", "RECORDING",
        "STOPPING", "CANCELING_START", "FAULT"
    };
    return (state < (sizeof(names) / sizeof(names[0]))) ? names[state]
                                                       : "UNKNOWN";
}

static void bt_send_handshake(void)
{
    char message[192];
    const String mac = WiFi.macAddress();

    std::snprintf(message, sizeof(message),
                  "{\"type\":\"handshake\",\"module\":\"BreathTrack-Main\","
                  "\"mac\":\"%s\",\"telemetryVersion\":%u}",
                  mac.c_str(), BT_WEB_PROTOCOL_VERSION);
    s_web_socket.sendTXT(message);
}

static void bt_queue_command(const uint8_t *payload, size_t length)
{
    char message[192];
    bt_web_command_t command = {};
    const size_t copy_length = (length < (sizeof(message) - 1U))
                                   ? length
                                   : (sizeof(message) - 1U);

    std::memcpy(message, payload, copy_length);
    message[copy_length] = '\0';
    if (std::strstr(message, "\"type\":\"command\"") == nullptr) {
        return;
    }
    if (std::strstr(message, "\"command\":\"start\"") != nullptr) {
        command.kind = BT_WEB_COMMAND_START;
        command.allow_degraded =
            std::strstr(message, "\"allowDegraded\":true") != nullptr;
    } else if (std::strstr(message, "\"command\":\"stop\"") != nullptr) {
        command.kind = BT_WEB_COMMAND_STOP;
    } else {
        return;
    }
    if ((s_command_queue == nullptr) ||
        (xQueueSend(s_command_queue, &command, 0U) != pdPASS)) {
        s_web_socket.sendTXT(
            "{\"type\":\"commandResult\",\"result\":\"QUEUE_FULL\"}");
    }
}

static void bt_web_socket_event(WStype_t type, uint8_t *payload, size_t length)
{
    switch (type) {
        case WStype_CONNECTED:
            s_web_socket_connected = true;
            Serial.println("WebSocket connected to BreathTrack backend.");
            bt_send_handshake();
            break;
        case WStype_DISCONNECTED:
            s_web_socket_connected = false;
            Serial.println("WebSocket disconnected; samples remain buffered.");
            break;
        case WStype_TEXT:
            bt_queue_command(payload, length);
            break;
        case WStype_ERROR:
            s_web_socket_connected = false;
            break;
        default:
            break;
    }
}

static void bt_encode_record(uint8_t *bytes, const bt_sensor_sample_t *sample)
{
    size_t offset = 0U;

    bytes[offset++] = sample->global_sensor_id;
    bytes[offset++] = sample->hub_id;
    bytes[offset++] = sample->port_id;
    bytes[offset++] = sample->accuracy;
    bt_write_u16(&bytes[offset], sample->sample_counter);
    offset += 2U;
    bt_write_u64(&bytes[offset], sample->timestamp_us);
    offset += 8U;
    for (uint8_t axis = 0U; axis < 3U; ++axis) {
        bt_write_i16(&bytes[offset], sample->accel_mg[axis]);
        offset += 2U;
    }
    for (uint8_t axis = 0U; axis < 3U; ++axis) {
        bt_write_i16(&bytes[offset], sample->gyro_cdeg_s[axis]);
        offset += 2U;
    }
    for (uint8_t axis = 0U; axis < 3U; ++axis) {
        bt_write_i16(&bytes[offset], sample->mag_dut[axis]);
        offset += 2U;
    }
    bt_write_u32(&bytes[offset], sample->validity_flags);
}

static void bt_send_sample_batch(void)
{
    bt_web_sample_item_t items[BT_WEB_BATCH_MAX_SAMPLES];
    uint8_t frame[BT_WEB_HEADER_SIZE +
                  BT_WEB_BATCH_MAX_SAMPLES * BT_WEB_RECORD_SIZE];
    uint16_t count = 0U;
    uint32_t session_id;

    if (!s_web_socket_connected || (s_sample_queue == nullptr) ||
        (uxQueueMessagesWaiting(s_sample_queue) == 0U)) {
        return;
    }
    if (xQueueReceive(s_sample_queue, &items[0], 0U) != pdPASS) {
        return;
    }
    session_id = items[0].session_id;
    count = 1U;
    while (count < BT_WEB_BATCH_MAX_SAMPLES) {
        bt_web_sample_item_t next;

        if ((xQueuePeek(s_sample_queue, &next, 0U) != pdPASS) ||
            (next.session_id != session_id) ||
            (xQueueReceive(s_sample_queue, &items[count], 0U) != pdPASS)) {
            break;
        }
        ++count;
    }

    frame[0] = 'B';
    frame[1] = 'T';
    frame[2] = 'W';
    frame[3] = 'S';
    frame[4] = BT_WEB_PROTOCOL_VERSION;
    frame[5] = BT_WEB_MESSAGE_SAMPLE_BATCH;
    bt_write_u16(&frame[6], count);
    bt_write_u32(&frame[8], session_id);
    bt_write_u32(&frame[12], s_batch_sequence++);
    for (uint16_t index = 0U; index < count; ++index) {
        bt_encode_record(&frame[BT_WEB_HEADER_SIZE +
                                index * BT_WEB_RECORD_SIZE],
                         &items[index].sample);
    }

    if (s_web_socket.sendBIN(frame,
                             BT_WEB_HEADER_SIZE + count * BT_WEB_RECORD_SIZE)) {
        g_bt_main_status.web_samples_sent += count;
        ++g_bt_main_status.web_batches_sent;
    } else {
        g_bt_main_status.web_send_failures += count;
    }
}

static void bt_send_command_results(void)
{
    bt_web_command_result_t result;

    while ((s_result_queue != nullptr) &&
           (xQueueReceive(s_result_queue, &result, 0U) == pdPASS)) {
        char message[192];

        std::snprintf(message, sizeof(message),
                      "{\"type\":\"commandResult\",\"command\":\"%s\","
                      "\"result\":\"%s\",\"sessionId\":%lu}",
                      bt_command_name(result.command), result.result,
                      static_cast<unsigned long>(result.session_id));
        s_web_socket.sendTXT(message);
    }
}

static void bt_send_status(uint32_t now_ms)
{
    bt_web_status_t status;
    char message[256];

    if ((uint32_t)(now_ms - s_last_status_ms) < BT_WEB_STATUS_PERIOD_MS) {
        return;
    }
    s_last_status_ms = now_ms;
    portENTER_CRITICAL(&s_status_lock);
    status = s_status;
    portEXIT_CRITICAL(&s_status_lock);
    std::snprintf(
        message, sizeof(message),
        "{\"type\":\"controllerStatus\",\"state\":\"%s\","
        "\"stateCode\":%u,\"requiredHubs\":%u,\"onlineHubs\":%u,"
        "\"configurationValidHubs\":%u,\"sensorsOnline\":%u,"
        "\"sessionId\":%lu,\"queueDepth\":%u,\"queueDrops\":%lu}",
        bt_state_name(status.controller_state), status.controller_state,
        status.required_hub_mask, status.online_hub_mask,
        status.configuration_valid_hub_mask, status.sensors_online,
        static_cast<unsigned long>(status.session_id),
        (s_sample_queue != nullptr)
            ? static_cast<unsigned>(uxQueueMessagesWaiting(s_sample_queue))
            : 0U,
        static_cast<unsigned long>(g_bt_main_status.web_sample_queue_drops));
    s_web_socket.sendTXT(message);
}

static void bt_publish_network_status(bool wifi_configured, bool server_configured)
{
    static uint32_t last_publish_ms = 0U;
    const uint32_t now_ms = millis();
    if ((last_publish_ms != 0U) &&
        ((uint32_t)(now_ms - last_publish_ms) < 250U)) {
        return;
    }
    last_publish_ms = now_ms;
    bt_network_status_t status = {};
    status.updated_ms = now_ms;
    status.valid = true;
    status.wifi_configured = wifi_configured;
    status.server_configured = server_configured;
    status.wifi_connected = WiFi.status() == WL_CONNECTED;
    status.server_connected = status.wifi_connected && s_web_socket_connected;
    if (status.wifi_connected) {
        bt_copy_string(status.ip_address, sizeof(status.ip_address),
                       WiFi.localIP().toString().c_str());
    }
    bt_network_status_validate(&status, now_ms);
    portENTER_CRITICAL(&s_network_lock);
    s_network_status = status;
    portEXIT_CRITICAL(&s_network_lock);
}

bool bt_web_gateway_network_snapshot(bt_network_status_t *status)
{
    if (status == nullptr) { return false; }
    portENTER_CRITICAL(&s_network_lock);
    *status = s_network_status;
    portEXIT_CRITICAL(&s_network_lock);
    bt_network_status_validate(status, millis());
    return status->valid;
}

static void bt_network_task(void *)
{
    char wifi_ssid[BT_WEB_WIFI_SSID_SIZE] = {};
    char wifi_password[BT_WEB_WIFI_PASSWORD_SIZE] = {};
    char websocket_host[BT_WEB_HOST_SIZE] = {};
    uint16_t websocket_port = BT_WEBSOCKET_PORT;

    for (;;) {
        const uint32_t now_ms = millis();

        if (s_configuration_changed) {
            s_configuration_changed = false;
            s_web_socket.disconnect();
            s_web_socket_started = false;
            s_web_socket_connected = false;
            WiFi.disconnect();
            s_last_wifi_attempt_ms = 0U;
        }
        (void)bt_copy_configuration(wifi_ssid, wifi_password,
                                    websocket_host, &websocket_port);
        if (wifi_ssid[0] == '\0') {
            bt_publish_network_status(false, websocket_host[0] != '\0');
            vTaskDelay(pdMS_TO_TICKS(250U));
            continue;
        }

        if (WiFi.status() != WL_CONNECTED) {
            s_web_socket_connected = false;
            if ((s_last_wifi_attempt_ms == 0U) ||
                ((uint32_t)(now_ms - s_last_wifi_attempt_ms) >=
                 BT_WEB_WIFI_RETRY_MS)) {
                s_last_wifi_attempt_ms = now_ms;
                WiFi.mode(WIFI_STA);
                WiFi.begin(wifi_ssid, wifi_password);
                Serial.printf("Connecting to Wi-Fi SSID '%s'...\n", wifi_ssid);
            }
        } else if (websocket_host[0] != '\0') {
            if (!s_web_socket_started) {
                s_web_socket.begin(websocket_host, websocket_port,
                                   "/ws/device");
                s_web_socket.onEvent(bt_web_socket_event);
                s_web_socket.setReconnectInterval(3000U);
                s_web_socket.enableHeartbeat(15000U, 3000U, 2U);
                s_web_socket_started = true;
                Serial.printf("WebSocket target ws://%s:%u/ws/device\n",
                              websocket_host, websocket_port);
            }
            s_web_socket.loop();
            if (s_web_socket_connected) {
                bt_send_command_results();
                bt_send_status(now_ms);
                bt_send_sample_batch();
            }
        }
        bt_publish_network_status(true, websocket_host[0] != '\0');
        vTaskDelay(pdMS_TO_TICKS(2U));
    }
}

bool bt_web_gateway_init(void)
{
    s_sample_queue = xQueueCreate(BT_WEB_SAMPLE_QUEUE_CAPACITY,
                                  sizeof(bt_web_sample_item_t));
    s_command_queue = xQueueCreate(BT_WEB_COMMAND_QUEUE_CAPACITY,
                                   sizeof(bt_web_command_t));
    s_result_queue = xQueueCreate(BT_WEB_RESULT_QUEUE_CAPACITY,
                                  sizeof(bt_web_command_result_t));
    s_config_mutex = xSemaphoreCreateMutex();
    if ((s_sample_queue == nullptr) || (s_command_queue == nullptr) ||
        (s_result_queue == nullptr) || (s_config_mutex == nullptr)) {
        return false;
    }
    bt_load_configuration();
    if ((s_wifi_ssid[0] == '\0') || (s_websocket_host[0] == '\0')) {
        Serial.println(
            "Web gateway waiting for configuration. Use the serial commands "
            "'wifi <ssid>|<password>' and 'server <host> [port]'.");
    }
    return xTaskCreatePinnedToCore(bt_network_task, "bt_web", 6144U, nullptr,
                                   4U, nullptr, 1) == pdPASS;
}

bool bt_web_gateway_configure_wifi(const char *ssid, const char *password)
{
    Preferences preferences;

    if ((ssid == nullptr) || (password == nullptr) || (ssid[0] == '\0') ||
        (std::strlen(ssid) >= BT_WEB_WIFI_SSID_SIZE) ||
        (std::strlen(password) >= BT_WEB_WIFI_PASSWORD_SIZE) ||
        !preferences.begin("bt-web", false)) {
        return false;
    }
    const bool saved = (preferences.putString("ssid", ssid) != 0U) &&
                       (preferences.putString("password", password) != 0U);
    preferences.end();
    if (!saved) {
        return false;
    }
    xSemaphoreTake(s_config_mutex, portMAX_DELAY);
    bt_copy_string(s_wifi_ssid, sizeof(s_wifi_ssid), ssid);
    bt_copy_string(s_wifi_password, sizeof(s_wifi_password), password);
    xSemaphoreGive(s_config_mutex);
    s_configuration_changed = true;
    return true;
}

bool bt_web_gateway_configure_server(const char *host, uint16_t port)
{
    Preferences preferences;

    if ((host == nullptr) || (host[0] == '\0') ||
        (std::strlen(host) >= BT_WEB_HOST_SIZE) || (port == 0U) ||
        !preferences.begin("bt-web", false)) {
        return false;
    }
    const bool saved = (preferences.putString("host", host) != 0U) &&
                       (preferences.putUShort("port", port) != 0U);
    preferences.end();
    if (!saved) {
        return false;
    }
    xSemaphoreTake(s_config_mutex, portMAX_DELAY);
    bt_copy_string(s_websocket_host, sizeof(s_websocket_host), host);
    s_websocket_port = port;
    xSemaphoreGive(s_config_mutex);
    s_configuration_changed = true;
    return true;
}

void bt_web_gateway_print_configuration(void)
{
    char ssid[BT_WEB_WIFI_SSID_SIZE];
    char password[BT_WEB_WIFI_PASSWORD_SIZE];
    char host[BT_WEB_HOST_SIZE];
    uint16_t port;
    const bool complete = bt_copy_configuration(ssid, password, host, &port);

    Serial.printf("NETWORK configured=%u wifi=%s ip=%s ws=%s:%u connected=%u\n",
                  complete ? 1U : 0U,
                  (ssid[0] != '\0') ? ssid : "<unset>",
                  (WiFi.status() == WL_CONNECTED)
                      ? WiFi.localIP().toString().c_str()
                      : "<disconnected>",
                  (host[0] != '\0') ? host : "<unset>", port,
                  s_web_socket_connected ? 1U : 0U);
    (void)password;
}

bool bt_web_gateway_publish_sample(const bt_sensor_sample_t *sample,
                                   uint32_t session_id)
{
    bt_web_sample_item_t item;

    if ((sample == nullptr) || (s_sample_queue == nullptr)) {
        return false;
    }
    item.sample = *sample;
    item.session_id = session_id;
    if (xQueueSend(s_sample_queue, &item, 0U) != pdPASS) {
        ++g_bt_main_status.web_sample_queue_drops;
        return false;
    }
    ++g_bt_main_status.web_samples_queued;
    return true;
}

bool bt_web_gateway_take_command(bt_web_command_t *command)
{
    return (command != nullptr) && (s_command_queue != nullptr) &&
           (xQueueReceive(s_command_queue, command, 0U) == pdPASS);
}

void bt_web_gateway_report_command_result(bt_web_command_kind_t command,
                                          const char *result,
                                          uint32_t session_id)
{
    bt_web_command_result_t item = {};

    if ((result == nullptr) || (s_result_queue == nullptr)) {
        return;
    }
    item.command = command;
    item.session_id = session_id;
    std::strncpy(item.result, result, sizeof(item.result) - 1U);
    (void)xQueueSend(s_result_queue, &item, 0U);
}

void bt_web_gateway_publish_status(uint8_t controller_state,
                                   uint8_t required_hub_mask,
                                   uint8_t online_hub_mask,
                                   uint8_t configuration_valid_hub_mask,
                                   uint8_t sensors_online,
                                   uint32_t session_id)
{
    portENTER_CRITICAL(&s_status_lock);
    s_status.controller_state = controller_state;
    s_status.required_hub_mask = required_hub_mask;
    s_status.online_hub_mask = online_hub_mask;
    s_status.configuration_valid_hub_mask = configuration_valid_hub_mask;
    s_status.sensors_online = sensors_online;
    s_status.session_id = session_id;
    portEXIT_CRITICAL(&s_status_lock);
}
