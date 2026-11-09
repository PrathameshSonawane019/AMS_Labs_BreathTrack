#include "status_display.h"
#include "board_pins.h"
#include "main_status.h"

#if BT_DISPLAY_PINS_VERIFIED
#include <Arduino.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <cstdio>
#include <cstring>

struct DisplayFrame {
    bt_live_health_snapshot_t health;
    bt_display_link_t link;
    bt_network_status_t network;
    uint32_t updated_ms;
    uint8_t transport_state;
};

static QueueHandle_t s_frames = nullptr;
static Adafruit_SSD1306 s_display(128, 64, &Wire, -1);
static uint32_t s_rx_rate_ms = 0U;
static uint32_t s_previous_rx_frames = 0U;
static uint32_t s_rx_rate = 0U;
static constexpr uint32_t DISPLAY_PAGE_MS = 10000U;

static bool display_acknowledges(void)
{
    Wire.beginTransmission(BT_DISPLAY_I2C_ADDRESS);
    return Wire.endTransmission() == 0U;
}

static void draw_count(const char *label, uint8_t value, uint8_t total, int16_t y)
{
    char count[12];
    std::snprintf(count, sizeof(count), "%u/%u", value, total);
    s_display.setTextSize(1);
    s_display.setCursor(0, y + 4);
    s_display.print(label);
    s_display.setTextSize(2);
    s_display.setCursor(128 - static_cast<int16_t>(std::strlen(count) * 12U), y);
    s_display.print(count);
}

static uint8_t page_hub(uint8_t mask, uint8_t ordinal)
{
    for (uint8_t hub = 0U; hub < BT_CAN_HUB_COUNT; ++hub) {
        if ((mask & (1U << hub)) != 0U) {
            if (ordinal == 0U) { return hub; }
            --ordinal;
        }
    }
    return BT_CAN_NO_HUB;
}

static void draw_hub_page(const DisplayFrame &frame, uint8_t hub)
{
    static const char *connectors[] = {"J4", "J5", "J6"};
    s_display.setCursor(0, 0);
    s_display.printf("Hub %u", hub + 1U);
    s_display.setCursor(0, 8);
    if ((frame.health.hubs_online_mask & (1U << hub)) == 0U) {
        s_display.print("Check hub power/CAN");
    } else {
        s_display.print("Hub online");
    }
    for (uint8_t port = 0U; port < BT_CAN_PORT_COUNT; ++port) {
        const uint8_t id = hub * BT_CAN_PORT_COUNT + port;
        const int16_t y = 16 + port * 16;
        const char *state = bt_live_sensor_state_name(frame.health.sensor_state[id]);
        s_display.setTextSize(2);
        s_display.setCursor(0, y);
        s_display.print(connectors[port]);
        s_display.setCursor(128 - static_cast<int16_t>(std::strlen(state) * 12U), y);
        s_display.print(state);
    }
}

static void draw_connection_value(const char *label, const char *value, int16_t y)
{
    s_display.setTextSize(1);
    s_display.setCursor(0, y + 4);
    s_display.print(label);
    s_display.setTextSize(2);
    s_display.setCursor(128 - static_cast<int16_t>(std::strlen(value) * 12U), y);
    s_display.print(value);
}

static void draw_network_page(const DisplayFrame &frame)
{
    bt_network_status_t network = frame.network;
    bt_network_status_validate(&network, millis());
    s_display.setTextSize(1);
    s_display.setCursor(0, 0);
    s_display.print("Wi-Fi / Server");
    s_display.setCursor(0, 8);
    if (!network.valid) { s_display.print("Network updating"); }
    else if (!network.wifi_configured) { s_display.print("Wi-Fi setup needed"); }
    else if (!network.wifi_connected) { s_display.print("Waiting for Wi-Fi"); }
    else if (!network.server_configured) { s_display.print("Server setup needed"); }
    else if (!network.server_connected) { s_display.print("Server disconnected"); }
    else { s_display.print("Connected"); }
    draw_connection_value("Wi-Fi", bt_network_wifi_label(&network), 16);
    draw_connection_value("Server", bt_network_server_label(&network), 32);
    s_display.setTextSize(1);
    s_display.setCursor(0, 56);
    if (network.ip_address[0]) { s_display.printf("IP: %s", network.ip_address); }
    else if (network.valid) { s_display.print("Check Wi-Fi settings"); }
}

static void render_frame(DisplayFrame frame)
{
    const bool stale = (uint32_t)(millis() - frame.updated_ms) > 1000U;
    const char *state = "Idle: start stream";

    if (stale) {
        frame.health.hubs_online = 0U;
        frame.health.sensors_online = 0U;
        frame.health.sensors_receiving = 0U;
        state = "Controller timeout";
    } else if (frame.transport_state == BT_MAIN_TWAI_RECOVERING) {
        state = "CAN recovering";
    } else if (frame.transport_state != BT_MAIN_TWAI_RUNNING) {
        state = "CAN offline";
    } else if (frame.health.controller_state == BT_CONTROLLER_RECORDING) {
        state = frame.health.sensors_receiving == frame.health.sensors_expected
                    ? "LIVE: all data" : "LIVE: data missing";
    } else if (frame.health.controller_state == BT_CONTROLLER_ARMING) {
        state = "Starting stream";
    } else if ((frame.health.controller_state == BT_CONTROLLER_STOPPING) ||
               (frame.health.controller_state == BT_CONTROLLER_CANCELING_START)) {
        state = "Stopping stream";
    } else if (frame.health.controller_state == BT_CONTROLLER_FAULT) {
        state = "Controller fault";
    } else if (frame.health.hubs_online < frame.health.hubs_expected) {
        state = "Waiting for hubs";
    }

    const uint32_t rate_now_ms = millis();
    if (s_rx_rate_ms == 0U) {
        s_rx_rate_ms = rate_now_ms;
        s_previous_rx_frames = frame.link.rx_frames;
    } else if ((uint32_t)(rate_now_ms - s_rx_rate_ms) >= 1000U) {
        s_rx_rate = (frame.link.rx_frames - s_previous_rx_frames) * 1000U /
                    (uint32_t)(rate_now_ms - s_rx_rate_ms);
        s_previous_rx_frames = frame.link.rx_frames;
        s_rx_rate_ms = rate_now_ms;
    }
    if (stale) { s_rx_rate = 0U; }
    g_bt_main_status.display_rx_rate = s_rx_rate;
    const uint8_t pages = frame.health.hubs_expected + 2U;
    const uint8_t page = stale ? 0U : static_cast<uint8_t>((millis() / DISPLAY_PAGE_MS) % pages);
    g_bt_main_status.display_page = page + 1U;
    s_display.clearDisplay();
    s_display.setTextColor(SSD1306_WHITE);
    s_display.setTextWrap(false);
    s_display.setTextSize(1);
    if (page == 0U) {
        s_display.setCursor(0, 0);
        s_display.print(frame.health.commissioning ? "BreathTrack BENCH" : "BreathTrack");
        draw_count("Hubs", frame.health.hubs_online, frame.health.hubs_expected, 16);
        draw_count("Sensors", frame.health.sensors_online, frame.health.sensors_expected, 32);
        draw_count("Data RX", frame.health.sensors_receiving, frame.health.sensors_expected, 48);
        s_display.setTextSize(1);
        s_display.setCursor(0, 8);
        s_display.print(state);
    } else if (page <= frame.health.hubs_expected) {
        draw_hub_page(frame, page_hub(frame.health.required_hub_mask, page - 1U));
    } else {
        draw_network_page(frame);
    }
    s_display.setTextSize(1);
    s_display.setCursor(110, 0);
    s_display.printf("%u/%u", page + 1U, pages);
    s_display.display();
    ++g_bt_main_status.display_updates;
}

static void display_task(void *)
{
    DisplayFrame frame = {};
    bool ready = false;
    uint32_t last_attempt_ms = 0U;

    Wire.begin(BT_DISPLAY_SDA_GPIO, BT_DISPLAY_SCL_GPIO, 400000U);
    Wire.setTimeOut(20U);
    for (;;) {
        (void)xQueueReceive(s_frames, &frame, 0U);
        if (!ready && ((last_attempt_ms == 0U) ||
                       ((uint32_t)(millis() - last_attempt_ms) >= 2000U))) {
            last_attempt_ms = millis();
            ready = display_acknowledges() &&
                    s_display.begin(SSD1306_SWITCHCAPVCC,
                                    BT_DISPLAY_I2C_ADDRESS, false, false);
            g_bt_main_status.display_ready = ready ? 1U : 0U;
            if (ready) {
                Serial.printf("OLED SSD1306 ready: 128x64 address=0x%02X SDA=%d SCL=%d\n",
                              BT_DISPLAY_I2C_ADDRESS, BT_DISPLAY_SDA_GPIO,
                              BT_DISPLAY_SCL_GPIO);
            } else {
                ++g_bt_main_status.display_errors;
                Serial.println("OLED not responding; display task will retry.");
            }
        }
        if (ready) {
            if (display_acknowledges()) {
                render_frame(frame);
            } else {
                ready = false;
                g_bt_main_status.display_ready = 0U;
                ++g_bt_main_status.display_errors;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(500U));
    }
}
#endif

bool bt_status_display_init(void)
{
#if BT_DISPLAY_PINS_VERIFIED
    s_frames = xQueueCreate(1U, sizeof(DisplayFrame));
    if (s_frames == nullptr) {
        return false;
    }
    if (xTaskCreatePinnedToCore(display_task, "bt_oled", 4096U,
                                nullptr, 1U, nullptr, 1) != pdPASS) {
        vQueueDelete(s_frames);
        s_frames = nullptr;
        return false;
    }
#endif
    return true;
}

void bt_status_display_publish(const bt_live_health_snapshot_t *snapshot,
                                const bt_display_link_t *link,
                                const bt_network_status_t *network,
                                uint8_t transport_state, uint32_t now_ms)
{
#if BT_DISPLAY_PINS_VERIFIED
    if ((snapshot != nullptr) && (link != nullptr) && (network != nullptr) && (s_frames != nullptr)) {
        const DisplayFrame frame = {*snapshot, *link, *network, now_ms, transport_state};
        (void)xQueueOverwrite(s_frames, &frame);
    }
#else
    (void)snapshot;
    (void)link;
    (void)network;
    (void)transport_state;
    (void)now_ms;
#endif
}
