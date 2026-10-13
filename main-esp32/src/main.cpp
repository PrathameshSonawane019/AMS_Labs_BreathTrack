#include <Arduino.h>
#include "board_pins.h"

#if BT_TWAI_PINS_VERIFIED
#include <Preferences.h>
#endif

#include <cstring>

#include "breathtrack_can.h"
#include "controller_core.h"
#include "main_status.h"
#include "sample_store.h"
#include "twai_receiver.h"

#if BT_TWAI_PINS_VERIFIED
#define BT_COMMAND_SEQUENCE_BLOCK 32767U
#endif
#define BT_SERIAL_COMMAND_LENGTH 64U
#define BT_RX_DRAIN_LIMIT 512U

volatile bt_main_status_t g_bt_main_status = {};

static bt_main_controller_t s_controller;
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
    bt_sample_store_publish(sample);
    ++g_bt_main_status.samples_emitted;
    g_bt_main_status.last_sample_sensor = sample->global_sensor_id;
    g_bt_main_status.last_sample_counter = sample->sample_counter;
}

static void controller_event(uint8_t hub_id,
                             const bt_can_event_t *event,
                             void *)
{
    ++g_bt_main_status.events_received;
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

    Serial.printf(
        "CTRL state=%s hubs=0x%02X/0x%02X cfg=0x%02X sensors=%u/12 session=%lu degraded=%u "
        "rx=%lu samples=%lu invalid=%lu gaps=%lu txfail=%lu busoff=%lu\n",
        bt_controller_state_name(s_controller.state),
        s_controller.online_hub_mask,
        s_controller.required_hub_mask,
        s_controller.configuration_valid_hub_mask,
        s_controller.sensors_online,
        static_cast<unsigned long>(s_controller.session_id),
        s_controller.session_degraded ? 1U : 0U,
        static_cast<unsigned long>(diagnostics.frames_received),
        static_cast<unsigned long>(diagnostics.samples_emitted),
        static_cast<unsigned long>(diagnostics.invalid_frames),
        static_cast<unsigned long>(diagnostics.vector_missing_reports),
        static_cast<unsigned long>(diagnostics.tx_failures),
        static_cast<unsigned long>(g_bt_main_status.bus_off_events));
}

static void print_help(void)
{
    Serial.println("Commands:");
    Serial.println("  status          show controller health and counters");
    Serial.println("  start           require all 4 hubs and all 12 sensors");
    Serial.println("  start degraded  allow missing sensors, but still require 4 hubs");
    Serial.println("  stop            drain and stop the active session");
    Serial.println("  help            show this command list");
}

static void execute_serial_command(const char *command)
{
    if (std::strcmp(command, "status") == 0) {
        print_status();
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
    bt_controller_init(&s_controller, BT_CONTROLLER_ALL_HUBS_MASK, now_ms,
                       controller_transmit, controller_sample, controller_event,
                       nullptr);
    bt_controller_seed_sequences(&s_controller, 0U);

    Serial.printf("BreathTrack ESP32 controller, CAN protocol v%u\n",
                  BT_CAN_PROTOCOL_VERSION);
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
    if (s_transport_ready) {
        bt_can_frame_t frame = {};
        uint16_t drained = 0U;

        while ((drained < BT_RX_DRAIN_LIMIT) && bt_twai_receive_frame(&frame)) {
            (void)bt_controller_ingest(&s_controller, &frame, now_ms);
            ++drained;
        }
        bt_controller_tick(&s_controller, now_ms);
        update_debug_status();

        if ((uint32_t)(now_ms - s_last_status_print_ms) >= 1000U) {
            s_last_status_print_ms = now_ms;
            print_status();
        }
    }
    delay(1);
}
