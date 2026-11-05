#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bno_shtp.h"
#include "breathtrack_can.h"
#include "hub_core.h"

#define ASSERT_TRUE(value) do { \
    if (!(value)) { \
        (void)fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #value); \
        return false; \
    } \
} while (0)

#define ASSERT_EQ(expected, actual) do { \
    const long long expected_value = (long long)(expected); \
    const long long actual_value = (long long)(actual); \
    if (expected_value != actual_value) { \
        (void)fprintf(stderr, "FAIL %s:%d: expected %lld, got %lld\n", \
                      __FILE__, __LINE__, expected_value, actual_value); \
        return false; \
    } \
} while (0)

typedef struct {
    uint8_t bytes[128];
    size_t length;
    bt_bno_measurement_t measurement;
    uint32_t measurements;
} bno_fixture_t;

static bool fixture_write(uint8_t port_id,
                          const uint8_t *bytes,
                          size_t length,
                          void *context)
{
    bno_fixture_t *fixture = (bno_fixture_t *)context;

    (void)port_id;
    if (length > sizeof(fixture->bytes)) {
        return false;
    }
    memcpy(fixture->bytes, bytes, length);
    fixture->length = length;
    return true;
}

static void fixture_measurement(uint8_t port_id,
                                const bt_bno_measurement_t *measurement,
                                void *context)
{
    bno_fixture_t *fixture = (bno_fixture_t *)context;

    (void)port_id;
    fixture->measurement = *measurement;
    ++fixture->measurements;
}

static bool test_fixed_point_conversions(void)
{
    bool saturated = true;
    const bt_bno_axis_transform_t identity = {{0U, 1U, 2U}, {1, 1, 1}};
    const bt_bno_axis_transform_t left_handed = {{1U, 0U, 2U}, {1, 1, 1}};
    const bt_bno_axis_transform_t rotated = {{1U, 0U, 2U}, {-1, 1, 1}};

    ASSERT_EQ(102, bt_bno_accel_q8_to_mg(256, &saturated));
    ASSERT_TRUE(!saturated);
    ASSERT_EQ(-102, bt_bno_accel_q8_to_mg(-256, &saturated));
    ASSERT_EQ(11191, bt_bno_gyro_q9_to_cdeg_s(1000, &saturated));
    ASSERT_EQ(10, bt_bno_mag_q4_to_dut(16, &saturated));
    ASSERT_TRUE(bt_bno_axis_transform_valid(&identity));
    ASSERT_TRUE(!bt_bno_axis_transform_valid(&left_handed));
    ASSERT_TRUE(bt_bno_axis_transform_valid(&rotated));
    return true;
}

static bool test_bno_decodes_timestamped_report(void)
{
    bt_bno_port_t port;
    bno_fixture_t fixture = {0};
    const uint8_t frame[] = {
        0x7E, 0x01,
        0x13, 0x00, 0x03, 0x00,
        0xFB, 0x0A, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x03, 0x02,
        0x00, 0x01, 0x00, 0xFF, 0x80, 0x00,
        0x7E
    };

    bt_bno_port_init(&port, 0U, NULL, 0U, fixture_write,
                     fixture_measurement, NULL, &fixture);
    bt_bno_port_feed(&port, frame, sizeof(frame), 1000000UL, 50U);

    ASSERT_EQ(1, fixture.measurements);
    ASSERT_EQ(BT_BNO_KIND_ACCELEROMETER, fixture.measurement.kind);
    ASSERT_EQ(102, fixture.measurement.x);
    ASSERT_EQ(-102, fixture.measurement.y);
    ASSERT_EQ(51, fixture.measurement.z);
    ASSERT_EQ(3, fixture.measurement.accuracy);
    ASSERT_EQ(999130UL, fixture.measurement.measurement_time_us);
    ASSERT_TRUE(fixture.measurement.timing_estimated);
    return true;
}

static bool test_bno_reassembles_continuations(void)
{
    bt_bno_port_t port;
    bno_fixture_t fixture = {0};
    const uint8_t first[] = {
        0x7E, 0x01, 0x13, 0x00, 0x03, 0x00,
        0xFB, 0x0A, 0x00, 0x00, 0x00, 0x01, 0x00, 0x7E
    };
    const uint8_t continuation[] = {
        0x7E, 0x01, 0x0C, 0x80, 0x03, 0x01,
        0x03, 0x02, 0x00, 0x01, 0x00, 0xFF, 0x80, 0x00, 0x7E
    };

    bt_bno_port_init(&port, 0U, NULL, 0U, fixture_write,
                     fixture_measurement, NULL, &fixture);
    bt_bno_port_feed(&port, first, sizeof(first), 1000000UL, 50U);
    ASSERT_EQ(0, fixture.measurements);
    ASSERT_TRUE(port.cargo_active);
    bt_bno_port_feed(&port, continuation, sizeof(continuation),
                     1000100UL, 50U);
    ASSERT_EQ(1, fixture.measurements);
    ASSERT_EQ(999157UL, fixture.measurement.measurement_time_us);
    ASSERT_TRUE(!port.cargo_active);
    return true;
}

static bool test_bno_configuration_handshake(void)
{
    bt_bno_port_t port;
    bno_fixture_t fixture = {0};
    const uint8_t advertisement[] = {
        0x7E, 0x01, 0x05, 0x00, 0x00, 0x00, 0x00, 0x7E
    };
    const uint8_t reset_complete[] = {
        0x7E, 0x01, 0x05, 0x00, 0x01, 0x00, 0x01, 0x7E
    };
    const uint8_t sh2_initialized[] = {
        0x7E, 0x01, 0x14, 0x00, 0x02, 0x00,
        0xF1, 0x00, 0x84, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x7E
    };
    const uint8_t buffer_status[] = {0x7E, 0x00, 0x40, 0x00, 0x7E};
    const uint8_t accel_feature[] = {
        0x7E, 0x01, 0x15, 0x00, 0x02, 0x01,
        0xFC, 0x01, 0x00, 0x00, 0x00, 0x20, 0x27, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x7E
    };
    const uint8_t gyro_feature[] = {
        0x7E, 0x01, 0x15, 0x00, 0x02, 0x02,
        0xFC, 0x02, 0x00, 0x00, 0x00, 0x10, 0x27, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x7E
    };
    const uint8_t mag_feature[] = {
        0x7E, 0x01, 0x15, 0x00, 0x02, 0x03,
        0xFC, 0x03, 0x00, 0x00, 0x00, 0x20, 0x4E, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x7E
    };

    bt_bno_port_init(&port, 1U, NULL, 0U, fixture_write,
                     fixture_measurement, NULL, &fixture);
    bt_bno_port_feed(&port, advertisement, sizeof(advertisement), 100U, 1U);
    bt_bno_port_tick(&port, 1U, true);
    ASSERT_EQ(BT_BNO_WAIT_READY, port.state);
    ASSERT_EQ(0, fixture.length);

    bt_bno_port_feed(&port, reset_complete, sizeof(reset_complete), 200U, 2U);
    bt_bno_port_tick(&port, 2U, true);
    ASSERT_EQ(BT_BNO_WAIT_READY, port.state);
    bt_bno_port_feed(&port, sh2_initialized, sizeof(sh2_initialized), 300U, 3U);
    bt_bno_port_tick(&port, 3U, true);
    ASSERT_EQ(BT_BNO_NEED_BUFFER_QUERY, port.state);

    bt_bno_port_tick(&port, 3U, true);
    ASSERT_EQ(3, fixture.length);
    ASSERT_EQ(0x7E, fixture.bytes[0]);
    ASSERT_EQ(0x00, fixture.bytes[1]);
    ASSERT_EQ(0x7E, fixture.bytes[2]);
    ASSERT_EQ(BT_BNO_WAIT_BUFFER_STATUS, port.state);

    bt_bno_port_feed(&port, buffer_status, sizeof(buffer_status), 400U, 4U);
    bt_bno_port_tick(&port, 4U, true);
    ASSERT_EQ(BT_BNO_NEED_BUFFER_QUERY, port.state);
    ASSERT_EQ(BT_BNO_ACTION_VERIFY_ACCEL, port.action);
    ASSERT_TRUE(fixture.length > 3U);

    bt_bno_port_tick(&port, 14U, true);
    bt_bno_port_feed(&port, buffer_status, sizeof(buffer_status), 500U, 15U);
    bt_bno_port_tick(&port, 15U, true);
    ASSERT_EQ(BT_BNO_WAIT_FEATURE_RESPONSE, port.state);
    bt_bno_port_feed(&port, accel_feature, sizeof(accel_feature), 600U, 16U);
    bt_bno_port_tick(&port, 16U, true);
    ASSERT_EQ(BT_BNO_ACTION_SET_GYRO, port.action);
    ASSERT_EQ(BT_BNO_NEED_BUFFER_QUERY, port.state);

    bt_bno_port_tick(&port, 26U, true);
    bt_bno_port_feed(&port, buffer_status, sizeof(buffer_status), 700U, 27U);
    bt_bno_port_tick(&port, 27U, true);
    ASSERT_EQ(BT_BNO_ACTION_VERIFY_GYRO, port.action);
    bt_bno_port_tick(&port, 37U, true);
    bt_bno_port_feed(&port, buffer_status, sizeof(buffer_status), 800U, 38U);
    bt_bno_port_tick(&port, 38U, true);
    ASSERT_EQ(BT_BNO_WAIT_FEATURE_RESPONSE, port.state);
    bt_bno_port_feed(&port, gyro_feature, sizeof(gyro_feature), 900U, 39U);
    bt_bno_port_tick(&port, 39U, true);
    ASSERT_EQ(BT_BNO_ACTION_SET_MAG, port.action);

    bt_bno_port_tick(&port, 49U, true);
    bt_bno_port_feed(&port, buffer_status, sizeof(buffer_status), 1000U, 50U);
    bt_bno_port_tick(&port, 50U, true);
    ASSERT_EQ(BT_BNO_ACTION_VERIFY_MAG, port.action);
    bt_bno_port_tick(&port, 60U, true);
    bt_bno_port_feed(&port, buffer_status, sizeof(buffer_status), 1100U, 61U);
    bt_bno_port_tick(&port, 61U, true);
    ASSERT_EQ(BT_BNO_WAIT_FEATURE_RESPONSE, port.state);
    ASSERT_TRUE(!bt_bno_port_configuration_complete(&port));
    bt_bno_port_feed(&port, mag_feature, sizeof(mag_feature), 1200U, 62U);
    bt_bno_port_tick(&port, 62U, true);
    ASSERT_EQ(BT_BNO_WAIT_REPORTS, port.state);
    ASSERT_TRUE(bt_bno_port_configuration_complete(&port));
    return true;
}

static bool test_bno_rejects_disabled_feature_response(void)
{
    bt_bno_port_t port;
    bno_fixture_t fixture = {0};
    const uint8_t disabled_accel[] = {
        0x7E, 0x01, 0x15, 0x00, 0x02, 0x00,
        0xFC, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x7E
    };

    bt_bno_port_init(&port, 0U, NULL, 0U, fixture_write,
                     fixture_measurement, NULL, &fixture);
    port.state = BT_BNO_WAIT_FEATURE_RESPONSE;
    port.action = BT_BNO_ACTION_VERIFY_ACCEL;
    bt_bno_port_feed(&port, disabled_accel, sizeof(disabled_accel),
                     100U, 1U);
    bt_bno_port_tick(&port, 1U, true);
    ASSERT_EQ(BT_BNO_WAIT_FEATURE_RESPONSE, port.state);
    ASSERT_TRUE(!bt_bno_port_configuration_complete(&port));

    bt_bno_port_tick(&port, 250U, true);
    ASSERT_EQ(BT_BNO_WAIT_FEATURE_RESPONSE, port.state);
    bt_bno_port_tick(&port, 251U, true);
    ASSERT_EQ(BT_BNO_BACKOFF, port.state);
    ASSERT_EQ(BT_BNO_ACTION_SOFTWARE_RESET, port.action);
    return true;
}

static bool test_bno_direct_reset_without_credit(void)
{
    bt_bno_port_t port;
    bno_fixture_t fixture = {0};
    const uint8_t expected[] = {
        0x7E, 0x01, 0x05, 0x00, 0x01, 0x00, 0x01, 0x7E
    };

    bt_bno_port_init(&port, 2U, NULL, 0U, fixture_write,
                     fixture_measurement, NULL, &fixture);
    ASSERT_EQ(0, port.tx_credit);
    ASSERT_TRUE(bt_bno_port_request_software_reset(&port, 250U));
    ASSERT_EQ(sizeof(expected), fixture.length);
    ASSERT_TRUE(memcmp(expected, fixture.bytes, sizeof(expected)) == 0);
    ASSERT_EQ(1, port.reset_attempts);
    ASSERT_EQ(BT_BNO_WAIT_ADVERTISEMENT, port.state);
    ASSERT_EQ(BT_BNO_ACTION_GET_ADVERTISEMENT, port.action);
    ASSERT_EQ(250, port.state_started_ms);
    ASSERT_EQ(250, port.last_packet_ms);
    ASSERT_EQ(0, port.tx_credit);
    return true;
}

static bool pop_tx(bt_hub_core_t *hub, bt_can_frame_t *frame)
{
    if (!bt_hub_core_tx_peek(hub, frame)) {
        return false;
    }
    bt_hub_core_tx_commit(hub);
    return true;
}

static bool set_all_ports_online(bt_hub_core_t *hub)
{
    const uint8_t accuracy[3] = {3U, 3U, 3U};
    uint8_t port;

    for (port = 0U; port < 3U; ++port) {
        bt_hub_core_update_port(hub, port, true, false, false,
                                accuracy, 0U, 0U, 0U);
    }
    return true;
}

static bool test_start_profile_reports_unsupported(void)
{
    bt_hub_core_t hub;
    bt_can_frame_t request = {0};
    bt_can_frame_t response;
    bt_can_ack_t ack;
    uint8_t hub_id;

    bt_hub_core_init(&hub, 2U, 0U, 0U, false, true, 0U);
    request.id = BT_CAN_ID_START;
    request.length = BT_CAN_FRAME_LENGTH;
    request.data[4] = 7U;
    request.data[6] = 9U;
    ASSERT_EQ(BT_HUB_OK, bt_hub_core_ingest_can(&hub, &request, 0U, 0U));
    ASSERT_TRUE(pop_tx(&hub, &response));
    ASSERT_EQ(BT_CAN_OK, bt_can_unpack_ack(&response, &hub_id, &ack));
    ASSERT_EQ(2, hub_id);
    ASSERT_EQ(BT_CAN_ID_START, ack.command_kind);
    ASSERT_EQ(BT_CAN_ACK_UNSUPPORTED, ack.result);
    ASSERT_EQ(9, ack.context);
    return true;
}

static bool test_config_ack_uses_base_command_kind(void)
{
    bt_hub_core_t hub;
    bt_can_config_t config = {0};
    bt_can_frame_t request;
    bt_can_frame_t response;
    bt_can_ack_t ack;
    uint8_t hub_id;

    bt_hub_core_init(&hub, 3U, 0U, 0U, false, true, 0U);
    config.opcode = 4U;
    config.command_sequence = 11U;
    config.value = 123U;
    ASSERT_EQ(BT_CAN_OK, bt_can_pack_config(3U, &config, &request));
    ASSERT_EQ(BT_HUB_OK, bt_hub_core_ingest_can(&hub, &request, 0U, 0U));
    ASSERT_TRUE(pop_tx(&hub, &response));
    ASSERT_EQ(BT_CAN_OK, bt_can_unpack_ack(&response, &hub_id, &ack));
    ASSERT_EQ(BT_CAN_ID_CONFIG_BASE, ack.command_kind);
    ASSERT_EQ(BT_CAN_ACK_UNSUPPORTED, ack.result);
    return true;
}

static bool test_session_sync_slot_and_drain(void)
{
    bt_hub_core_t hub;
    bt_can_start_t start = {0};
    bt_can_stop_t stop = {0};
    bt_can_sync_t sync = {0};
    bt_can_frame_t frame;
    bt_can_frame_t output;
    bt_can_route_t route;
    bt_can_vector_t vector;
    bt_can_ack_t ack;
    uint8_t hub_id;

    bt_hub_core_init(&hub, 0U, 0U, 0U, false, true, 0U);
    hub.boot_event_pending = false;
    hub.next_heartbeat_ms = 1000U;
    ASSERT_TRUE(set_all_ports_online(&hub));
    start.session_id = 0x12345678UL;
    start.command_sequence = 1U;
    start.profile = BT_CAN_PROFILE_BASELINE;
    ASSERT_EQ(BT_CAN_OK, bt_can_pack_start(&start, &frame));
    ASSERT_EQ(BT_HUB_OK, bt_hub_core_ingest_can(&hub, &frame, 0U, 0U));
    ASSERT_EQ(BT_HUB_STATE_ARMED, hub.state);
    ASSERT_TRUE(pop_tx(&hub, &output));

    sync.main_time_ms = 5000U;
    sync.sync_sequence = 100U;
    sync.flags = BT_CAN_SYNC_TIME_VALID | BT_CAN_SYNC_SESSION_ACTIVE |
                 BT_CAN_SYNC_DISCONTINUITY;
    ASSERT_EQ(BT_CAN_OK, bt_can_pack_sync(&sync, &frame));
    ASSERT_EQ(BT_HUB_OK,
              bt_hub_core_ingest_can(&hub, &frame, 1000000UL, 1U));
    ASSERT_EQ(BT_HUB_STATE_RECORDING, hub.state);
    ASSERT_TRUE(pop_tx(&hub, &output));
    ASSERT_EQ(BT_CAN_KIND_ANCHOR,
              (bt_can_decode_id(output.id, &route), route.kind));

    ASSERT_EQ(BT_HUB_OK,
              bt_hub_core_ingest_measurement(&hub, 0U,
                  BT_CAN_SENSOR_ACCELEROMETER, 1, 2, 3, 3U,
                  1015000UL, 2U, true, false));
    ASSERT_TRUE(pop_tx(&hub, &output));
    ASSERT_EQ(BT_CAN_OK, bt_can_unpack_vector(&output, &route, &vector));
    ASSERT_EQ(2, vector.sample_counter);

    stop.session_id = start.session_id;
    stop.command_sequence = 2U;
    stop.shutdown_policy = BT_CAN_STOP_DRAIN_BEFORE_ACK;
    ASSERT_EQ(BT_CAN_OK, bt_can_pack_stop(&stop, &frame));
    ASSERT_EQ(BT_HUB_OK, bt_hub_core_ingest_can(&hub, &frame, 0U, 3U));
    ASSERT_EQ(BT_HUB_STATE_DRAINING, hub.state);
    ASSERT_EQ(0, bt_hub_core_tx_pending(&hub));

    stop.command_sequence = 3U;
    ASSERT_EQ(BT_CAN_OK, bt_can_pack_stop(&stop, &frame));
    ASSERT_EQ(BT_HUB_OK, bt_hub_core_ingest_can(&hub, &frame, 0U, 3U));
    ASSERT_TRUE(pop_tx(&hub, &output));
    ASSERT_EQ(BT_CAN_OK, bt_can_unpack_ack(&output, &hub_id, &ack));
    ASSERT_EQ(3, ack.command_sequence);
    ASSERT_EQ(BT_CAN_ACK_BUSY, ack.result);

    bt_hub_core_tick(&hub, 3U, 0U, true);
    ASSERT_EQ(BT_HUB_STATE_IDLE, hub.state);
    ASSERT_TRUE(pop_tx(&hub, &output));
    ASSERT_EQ(BT_CAN_OK, bt_can_unpack_ack(&output, &hub_id, &ack));
    ASSERT_EQ(BT_CAN_ID_STOP, ack.command_kind);
    ASSERT_EQ(BT_CAN_ACK_OK, ack.result);
    ASSERT_EQ(2, ack.command_sequence);
    ASSERT_EQ(start.session_id, ack.context);
    return true;
}

static bool test_sync_sequence_rollover(void)
{
    bt_hub_core_t hub;
    bt_can_start_t start = {0};
    bt_can_sync_t sync = {0};
    bt_can_frame_t frame;
    bt_can_frame_t output;
    bt_can_anchor_t anchor;
    uint8_t hub_id;

    bt_hub_core_init(&hub, 1U, 0U, 0U, false, true, 0U);
    hub.boot_event_pending = false;
    hub.next_heartbeat_ms = 1000U;
    ASSERT_TRUE(set_all_ports_online(&hub));
    start.session_id = 7U;
    start.command_sequence = 1U;
    ASSERT_EQ(BT_CAN_OK, bt_can_pack_start(&start, &frame));
    ASSERT_EQ(BT_HUB_OK, bt_hub_core_ingest_can(&hub, &frame, 0U, 0U));
    ASSERT_TRUE(pop_tx(&hub, &output));

    sync.main_time_ms = 1000U;
    sync.sync_sequence = 65530U;
    sync.flags = BT_CAN_SYNC_TIME_VALID | BT_CAN_SYNC_SESSION_ACTIVE |
                 BT_CAN_SYNC_DISCONTINUITY;
    ASSERT_EQ(BT_CAN_OK, bt_can_pack_sync(&sync, &frame));
    ASSERT_EQ(BT_HUB_OK,
              bt_hub_core_ingest_can(&hub, &frame, 1000000U, 0U));
    ASSERT_TRUE(pop_tx(&hub, &output));

    sync.main_time_ms = 2100U;
    sync.sync_sequence = 5U;
    sync.flags = BT_CAN_SYNC_TIME_VALID | BT_CAN_SYNC_SESSION_ACTIVE;
    ASSERT_EQ(BT_CAN_OK, bt_can_pack_sync(&sync, &frame));
    ASSERT_EQ(BT_HUB_OK,
              bt_hub_core_ingest_can(&hub, &frame, 2100000U, 0U));
    ASSERT_TRUE(pop_tx(&hub, &output));
    ASSERT_EQ(BT_CAN_OK, bt_can_unpack_anchor(&output, &hub_id, &anchor));
    ASSERT_EQ(1, hub_id);
    ASSERT_EQ(110, anchor.sample_counter);
    ASSERT_EQ(2100000U, anchor.local_time_us);
    ASSERT_EQ(5, anchor.sync_sequence);
    ASSERT_EQ(11, hub.sync_beacons_since_activation);
    return true;
}

int main(void)
{
    const struct {
        const char *name;
        bool (*function)(void);
    } tests[] = {
        {"fixed point conversions", test_fixed_point_conversions},
        {"BNO report decoding", test_bno_decodes_timestamped_report},
        {"BNO continuation reassembly", test_bno_reassembles_continuations},
        {"BNO configuration handshake", test_bno_configuration_handshake},
        {"BNO disabled feature rejection",
         test_bno_rejects_disabled_feature_response},
        {"BNO direct reset without credit",
         test_bno_direct_reset_without_credit},
        {"unsupported start profile", test_start_profile_reports_unsupported},
        {"config ACK command kind", test_config_ack_uses_base_command_kind},
        {"session sync slot and drain", test_session_sync_slot_and_drain},
        {"sync sequence rollover", test_sync_sequence_rollover},
    };
    size_t index;

    for (index = 0U; index < (sizeof(tests) / sizeof(tests[0])); ++index) {
        if (!tests[index].function()) {
            (void)fprintf(stderr, "Test failed: %s\n", tests[index].name);
            return 1;
        }
        (void)printf("PASS %s\n", tests[index].name);
    }
    return 0;
}
