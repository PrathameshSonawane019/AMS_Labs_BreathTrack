#include <Arduino.h>
#include "board_pins.h"

#if BT_TWAI_PINS_VERIFIED
#include <Preferences.h>
#endif

#include <cstdio>
#include <cstring>

#include "breathtrack_can.h"
#include "controller_core.h"
#include "main_status.h"
#include "live_health.h"
#include "sample_store.h"
#include "status_display.h"
#include "twai_receiver.h"
#include "web_gateway.h"

#if BT_TWAI_PINS_VERIFIED
#define BT_COMMAND_SEQUENCE_BLOCK 32767U
#endif
#define BT_SERIAL_COMMAND_LENGTH 160U
#define BT_RX_DRAIN_LIMIT 512U

#ifndef BT_REQUIRED_HUB_MASK
#define BT_REQUIRED_HUB_MASK BT_CONTROLLER_ALL_HUBS_MASK
#endif
#ifndef BT_COMMISSIONING_ALLOW_UNVERIFIED
#define BT_COMMISSIONING_ALLOW_UNVERIFIED 0
#endif

volatile bt_main_status_t g_bt_main_status = {};

static bt_main_controller_t s_controller;
static bt_live_health_t s_live_health;
static bt_live_health_snapshot_t s_live_snapshot;
static uint32_t s_last_display_publish_ms = 0U;
static bool s_transport_ready = false;
static uint32_t s_next_session_id = 1U;
static uint32_t s_last_status_print_ms = 0U;
static char s_serial_command[BT_SERIAL_COMMAND_LENGTH];
static size_t s_serial_command_length = 0U;

static bool codec_self_test(void)
{
    const bt_can_vector_t expected = {1000, -250, 42, 513U};
    bt_can_frame_t frame = {};
    bt_can_route_t route = {};
    bt_can_vector_t decoded = {};
    const uint8_t golden[BT_CAN_FRAME_LENGTH] = {0xE8U, 0x03U, 0x06U, 0xFFU,
                                                 0x2AU, 0x00U, 0x01U, 0x02U};

    if (bt_can_pack_vector(2U, 1U, BT_CAN_SENSOR_GYROSCOPE, &expected, &frame) !=
        BT_CAN_OK) {
        return false;
    }
    if ((frame.id != 0x149U) || (frame.length != BT_CAN_FRAME_LENGTH)) {
        return false;
    }
    for (size_t index = 0U; index < BT_CAN_FRAME_LENGTH; ++index) {
        if (frame.data[index] != golden[index]) {
            return false;
        }
    }
    if (bt_can_unpack_vector(&frame, &route, &decoded) != BT_CAN_OK) {
        return false;
    }
    return (route.hub_id == 2U) && (route.port_id == 1U) &&
           (route.sensor_type == BT_CAN_SENSOR_GYROSCOPE) &&
           (decoded.x == expected.x) && (decoded.y == expected.y) &&
           (decoded.z == expected.z) &&
           (decoded.sample_counter == expected.sample_counter);
}

#if BT_TWAI_PINS_VERIFIED
static uint16_t reserve_command_sequence_block(void)
{
    Preferences preferences;
    uint16_t base = 0U;

    if (!preferences.begin("bt-main", false)) {
        return 0U;
    }
    base = preferences.getUShort("seq-base", 0U);
    preferences.putUShort("seq-base",
                          static_cast<uint16_t>(base + BT_COMMAND_SEQUENCE_BLOCK));
    preferences.end();
    return base;
}
#endif

static bool controller_transmit(const bt_can_frame_t *frame, void *)
{
    return bt_twai_transmit_frame(frame);
}

static void controller_sample(const bt_sensor_sample_t *sample, void *)
{
    bt_live_health_note_sample(&s_live_health, sample, s_controller.session_id, millis());
    bt_sample_store_publish(sample);
    (void)bt_web_gateway_publish_sample(sample, s_controller.session_id);
    ++g_bt_main_status.samples_emitted;
    g_bt_main_status.last_sample_sensor = sample->global_sensor_id;
    g_bt_main_status.last_sample_counter = sample->sample_counter;
}

static void controller_event(uint8_t hub_id,
                             const bt_can_event_t *event,
                             void *)
{
    ++g_bt_main_status.events_received;
    bt_live_health_note_event(&s_live_health, hub_id, event, millis());
    Serial.printf("EVENT hub=%u code=%u port=%u severity=%u value=%u flags=0x%02X\n",
                  hub_id, event->event_code, event->port_id, event->severity,
                  event->value, event->flags);
}

static const char *controller_result_name(bt_controller_result_t result)
{
    switch (result) {
        case BT_CONTROLLER_OK:
            return "OK";
        case BT_CONTROLLER_E_NULL:
            return "NULL";
        case BT_CONTROLLER_E_STATE:
            return "STATE";
        case BT_CONTROLLER_E_HUBS_MISSING:
            return "HUBS_MISSING";
        case BT_CONTROLLER_E_SENSORS_MISSING:
            return "SENSORS_MISSING";
        case BT_CONTROLLER_E_PROTOCOL:
            return "PROTOCOL";
        case BT_CONTROLLER_E_TRANSPORT:
            return "TRANSPORT";
        case BT_CONTROLLER_E_CONFIGURATION:
            return "CONFIGURATION";
        default:
            return "UNKNOWN";
    }
}

static void update_debug_status(void)
{
    g_bt_main_status.controller_state = static_cast<uint8_t>(s_controller.state);
    g_bt_main_status.hubs_online_mask = s_controller.online_hub_mask;
    g_bt_main_status.hubs_configuration_valid_mask =
        s_controller.configuration_valid_hub_mask;
    g_bt_main_status.sensors_online = s_controller.sensors_online;
    g_bt_main_status.last_session_id = s_controller.session_id;
}

static void print_status(void)
{
    const bt_controller_diagnostics_t &diagnostics = s_controller.diagnostics;
    bt_live_health_snapshot(&s_live_health, &s_controller,
                            g_bt_main_status.state == BT_MAIN_TWAI_RUNNING,
                            millis(), &s_live_snapshot);

    Serial.printf(
        "CTRL state=%s hubs=0x%02X/0x%02X cfg=0x%02X sensors=%u/%u data=%u/%u session=%lu degraded=%u "
        "rx=%lu samples=%lu invalid=%lu gaps=%lu txfail=%lu busoff=%lu\n",
        bt_controller_state_name(s_controller.state),
        s_controller.online_hub_mask,
        s_controller.required_hub_mask,
        s_controller.configuration_valid_hub_mask,
        s_live_snapshot.sensors_online,
        s_live_snapshot.sensors_expected,
        s_live_snapshot.sensors_receiving,
        s_live_snapshot.sensors_expected,
        static_cast<unsigned long>(s_controller.session_id),
        s_controller.session_degraded ? 1U : 0U,
        static_cast<unsigned long>(diagnostics.frames_received),
        static_cast<unsigned long>(diagnostics.samples_emitted),
        static_cast<unsigned long>(diagnostics.invalid_frames),
        static_cast<unsigned long>(diagnostics.vector_missing_reports),
        static_cast<unsigned long>(diagnostics.tx_failures),
        static_cast<unsigned long>(g_bt_main_status.bus_off_events));
    Serial.printf(
        "WEB queued=%lu sent=%lu batches=%lu drops=%lu sendfail=%lu\n",
        static_cast<unsigned long>(g_bt_main_status.web_samples_queued),
        static_cast<unsigned long>(g_bt_main_status.web_samples_sent),
        static_cast<unsigned long>(g_bt_main_status.web_batches_sent),
        static_cast<unsigned long>(g_bt_main_status.web_sample_queue_drops),
        static_cast<unsigned long>(g_bt_main_status.web_send_failures));
    Serial.printf("OLED ready=%u updates=%lu errors=%lu page=%u CANrx=%lu/s\n",
                  g_bt_main_status.display_ready,
                  static_cast<unsigned long>(g_bt_main_status.display_updates),
                  static_cast<unsigned long>(g_bt_main_status.display_errors),
                  g_bt_main_status.display_page,
                  static_cast<unsigned long>(g_bt_main_status.display_rx_rate));
    bt_network_status_t network = {};
    (void)bt_web_gateway_network_snapshot(&network);
    Serial.printf("NET wifi=%s server=%s ip=%s\n",
                  bt_network_wifi_label(&network), bt_network_server_label(&network),
                  network.ip_address[0] ? network.ip_address : "-");
}

static void print_sensor_details(void)
{
    static const char *connectors[] = {"J4", "J5", "J6"};
    bt_live_health_snapshot(&s_live_health, &s_controller,
                            g_bt_main_status.state == BT_MAIN_TWAI_RUNNING,
                            millis(), &s_live_snapshot);
    for (uint8_t hub = 0U; hub < BT_CAN_HUB_COUNT; ++hub) {
        if ((s_live_snapshot.required_hub_mask & (1U << hub)) == 0U) { continue; }
        for (uint8_t port = 0U; port < BT_CAN_PORT_COUNT; ++port) {
            const uint8_t id = hub * BT_CAN_PORT_COUNT + port;
            const uint16_t bit = static_cast<uint16_t>(1U << id);
            char resets[12] = "?";
            char parser[6] = "?";
            if ((s_live_snapshot.reset_known_mask & bit) != 0U) {
                std::snprintf(resets, sizeof(resets), "%s%u",
                              (s_live_snapshot.reset_low_only_mask & bit) ? "~" : "",
                              s_live_snapshot.sensor_reset_count[id]);
            }
            if ((s_live_snapshot.parser_known_mask & bit) != 0U) {
                std::snprintf(parser, sizeof(parser), "%u",
                              s_live_snapshot.sensor_parser_error_low[id]);
            }
            Serial.printf("SENSOR hub=%u id=%u connector=%s state=%s rate=%u/s R=%s P=%s\n",
                          hub + 1U, hub, connectors[port],
                          bt_live_sensor_state_name(s_live_snapshot.sensor_state[id]),
                          s_live_snapshot.sensor_rate[id], resets, parser);
        }
    }
}

static void print_help(void)
{
    bt_live_health_snapshot(&s_live_health, &s_controller, false,
                            millis(), &s_live_snapshot);
    Serial.println("Commands:");
    Serial.println("  status          show controller health and counters");
    Serial.println("  sensors         show each connector's live/recovery state, R resets, P parser errors");
    Serial.printf("  start           require %u selected hubs and %u sensors\n",
                  s_live_snapshot.hubs_expected, s_live_snapshot.sensors_expected);
    Serial.printf("  start degraded  allow missing sensors, require %u selected hubs\n",
                  s_live_snapshot.hubs_expected);
    Serial.println("  stop            drain and stop the active session");
    Serial.println("  wifi <ssid>|<password>  save Wi-Fi credentials to NVS");
    Serial.println("  server <host> [port]    save backend address to NVS");
    Serial.println("  network         show Wi-Fi/WebSocket status (never prints password)");
    Serial.println("  help            show this command list");
}

static void execute_serial_command(const char *command)
{
    if (std::strcmp(command, "status") == 0) {
        print_status();
    } else if (std::strcmp(command, "sensors") == 0) {
        print_sensor_details();
    } else if ((std::strcmp(command, "start") == 0) ||
               (std::strcmp(command, "start degraded") == 0)) {
        const bool degraded = std::strcmp(command, "start degraded") == 0;
        const uint32_t session_id = s_next_session_id++;
        const bt_controller_result_t result =
            bt_controller_start_session(&s_controller, session_id, degraded, millis());
        Serial.printf("START session=%lu result=%s\n",
                      static_cast<unsigned long>(session_id),
                      controller_result_name(result));
    } else if (std::strcmp(command, "stop") == 0) {
        const bt_controller_result_t result =
            bt_controller_stop_session(&s_controller, millis());
        Serial.printf("STOP result=%s\n", controller_result_name(result));
    } else if (std::strncmp(command, "wifi ", 5U) == 0) {
        const char *arguments = &command[5];
        const char *separator = std::strchr(arguments, '|');
        char ssid[33] = {};
        char password[65] = {};

        if ((separator == nullptr) ||
            ((size_t)(separator - arguments) >= sizeof(ssid)) ||
            (std::strlen(separator + 1) >= sizeof(password))) {
            Serial.println("WIFI result=INVALID format: wifi <ssid>|<password>");
        } else {
            std::memcpy(ssid, arguments, (size_t)(separator - arguments));
            std::strncpy(password, separator + 1, sizeof(password) - 1U);
            Serial.printf("WIFI result=%s\n",
                          bt_web_gateway_configure_wifi(ssid, password)
                              ? "OK"
                              : "FAILED");
        }
    } else if (std::strncmp(command, "server ", 7U) == 0) {
        char host[64] = {};
        unsigned port = 8000U;
        const int parsed = std::sscanf(&command[7], "%63s %u", host, &port);

        if ((parsed < 1) || (port == 0U) || (port > 65535U)) {
            Serial.println("SERVER result=INVALID format: server <host> [port]");
        } else {
            Serial.printf("SERVER result=%s\n",
                          bt_web_gateway_configure_server(
                              host, static_cast<uint16_t>(port))
                              ? "OK"
                              : "FAILED");
        }
    } else if (std::strcmp(command, "network") == 0) {
        bt_web_gateway_print_configuration();
    } else if (std::strcmp(command, "help") == 0) {
        print_help();
    } else if (command[0] != '\0') {
        Serial.printf("Unknown command: %s\n", command);
        print_help();
    }
}

static void service_serial_commands(void)
{
    while (Serial.available() > 0) {
        const char value = static_cast<char>(Serial.read());

        if ((value == '\r') || (value == '\n')) {
            if (s_serial_command_length > 0U) {
                s_serial_command[s_serial_command_length] = '\0';
                execute_serial_command(s_serial_command);
                s_serial_command_length = 0U;
            }
        } else if ((value >= 32) && (value <= 126) &&
                   (s_serial_command_length < (BT_SERIAL_COMMAND_LENGTH - 1U))) {
            s_serial_command[s_serial_command_length++] = value;
        }
    }
}

static void service_web_commands(void)
{
    bt_web_command_t command;

    while (bt_web_gateway_take_command(&command)) {
        if (command.kind == BT_WEB_COMMAND_START) {
            const uint32_t session_id = s_next_session_id++;
            const bt_controller_result_t result =
                bt_controller_start_session(&s_controller, session_id,
                                            command.allow_degraded, millis());
            bt_web_gateway_report_command_result(
                command.kind, controller_result_name(result), session_id);
            Serial.printf("WEB START session=%lu result=%s\n",
                          static_cast<unsigned long>(session_id),
                          controller_result_name(result));
        } else if (command.kind == BT_WEB_COMMAND_STOP) {
            const uint32_t session_id = s_controller.session_id;
            const bt_controller_result_t result =
                bt_controller_stop_session(&s_controller, millis());
            bt_web_gateway_report_command_result(
                command.kind, controller_result_name(result), session_id);
            Serial.printf("WEB STOP session=%lu result=%s\n",
                          static_cast<unsigned long>(session_id),
                          controller_result_name(result));
        }
    }
}

void setup(void)
{
    Serial.begin(115200);
    delay(100);

    const uint32_t now_ms = millis();
    g_bt_main_status.magic = BT_MAIN_STATUS_MAGIC;
    g_bt_main_status.protocol_version = BT_CAN_PROTOCOL_VERSION;
    g_bt_main_status.pins_verified = BT_TWAI_PINS_VERIFIED;
    g_bt_main_status.state = BT_MAIN_BOOTING;
    g_bt_main_status.codec_self_test_ok = codec_self_test() ? 1U : 0U;
    bt_sample_store_init();
    bt_live_health_init(&s_live_health);
    bt_controller_init(&s_controller, BT_REQUIRED_HUB_MASK, now_ms,
                       controller_transmit, controller_sample, controller_event,
                       nullptr);
    bt_controller_set_commissioning_mode(
        &s_controller, BT_COMMISSIONING_ALLOW_UNVERIFIED != 0);
    bt_controller_seed_sequences(&s_controller, 0U);
    if (!bt_status_display_init()) {
        Serial.println("OLED task initialization failed; controller continues.");
    }
    if (!bt_web_gateway_init()) {
        Serial.println("FATAL: web gateway queue/task initialization failed.");
    }

    Serial.printf("BreathTrack ESP32 controller, CAN protocol v%u\n",
                  BT_CAN_PROTOCOL_VERSION);
    Serial.printf("Required hub mask: 0x%02X, commissioning=%u\n",
                  BT_REQUIRED_HUB_MASK,
                  BT_COMMISSIONING_ALLOW_UNVERIFIED != 0 ? 1U : 0U);
    if (g_bt_main_status.codec_self_test_ok == 0U) {
        g_bt_main_status.state = BT_MAIN_CODEC_FAILED;
        Serial.println("FATAL: shared CAN codec self-test failed; transport not started.");
        return;
    }

#if BT_TWAI_PINS_VERIFIED
    if (bt_start_twai_transport()) {
        s_transport_ready = true;
        bt_controller_seed_sequences(&s_controller, reserve_command_sequence_block());
        Serial.printf("TWAI active at 1 Mbit/s: TX GPIO%d, RX GPIO%d\n",
                      BT_TWAI_TX_GPIO, BT_TWAI_RX_GPIO);
        print_help();
    } else {
        Serial.printf("FATAL: TWAI transport failed to start, state=%u\n",
                      g_bt_main_status.state);
    }
#else
    g_bt_main_status.state = BT_MAIN_PINS_NOT_VERIFIED;
    Serial.println(
        "TWAI intentionally disabled: verify J4 pads 8/9 to the populated ESP32 first.");
    Serial.println("The controller core is compiled, but no CAN GPIO is touched.");
#endif
}

void loop(void)
{
    const uint32_t now_ms = millis();

    service_serial_commands();
    service_web_commands();
    if (s_transport_ready) {
        bt_can_frame_t frame = {};
        uint16_t drained = 0U;

        while ((drained < BT_RX_DRAIN_LIMIT) && bt_twai_receive_frame(&frame)) {
            if (bt_controller_ingest(&s_controller, &frame, now_ms) == BT_CONTROLLER_OK) {
                bt_live_health_note_status(&s_live_health, &frame, now_ms);
            }
            ++drained;
        }
        bt_controller_tick(&s_controller, now_ms);
        update_debug_status();
        bt_web_gateway_publish_status(
            static_cast<uint8_t>(s_controller.state),
            s_controller.required_hub_mask,
            s_controller.online_hub_mask,
            s_controller.configuration_valid_hub_mask,
            s_controller.sensors_online,
            s_controller.session_id);

        if ((uint32_t)(now_ms - s_last_status_print_ms) >= 1000U) {
            s_last_status_print_ms = now_ms;
            print_status();
        }
    }
    /* Samples may have arrived after this loop's original time snapshot. */
    const uint32_t display_now_ms = millis();
    if ((uint32_t)(display_now_ms - s_last_display_publish_ms) >= 250U) {
        s_last_display_publish_ms = display_now_ms;
        bt_live_health_snapshot(&s_live_health, &s_controller,
                                g_bt_main_status.state == BT_MAIN_TWAI_RUNNING,
                                display_now_ms, &s_live_snapshot);
        g_bt_main_status.sensors_receiving = s_live_snapshot.sensors_receiving;
        const bt_display_link_t link = {
            g_bt_main_status.rx_total,
            s_controller.diagnostics.vector_missing_reports,
            g_bt_main_status.tx_errors,
            g_bt_main_status.bus_off_events,
            g_bt_main_status.rx_app_queue_full
        };
        bt_network_status_t network = {};
        (void)bt_web_gateway_network_snapshot(&network);
        bt_status_display_publish(&s_live_snapshot, &link, &network,
                                  g_bt_main_status.state, display_now_ms);
    }
    delay(1);
}
