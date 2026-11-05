#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "breathtrack_can.h"
#include "controller_core.h"

#define TEST_TX_CAPACITY 256U
#define TEST_SAMPLE_CAPACITY 64U

static unsigned long g_checks = 0UL;
static unsigned long g_failures = 0UL;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++g_checks;                                                             \
        if (!(condition)) {                                                     \
            ++g_failures;                                                       \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);        \
        }                                                                       \
    } while (0)

typedef struct {
    bt_can_frame_t tx[TEST_TX_CAPACITY];
    bt_sensor_sample_t samples[TEST_SAMPLE_CAPACITY];
    uint32_t tx_count;
    uint32_t sample_count;
    uint32_t event_count;
    bool reject_tx;
} test_sink_t;

static bool test_tx(const bt_can_frame_t *frame, void *context)
{
    test_sink_t *sink = (test_sink_t *)context;

    if (sink->reject_tx) {
        return false;
    }
    if (sink->tx_count >= TEST_TX_CAPACITY) {
        return false;
    }
    sink->tx[sink->tx_count++] = *frame;
    return true;
}

static void test_sample(const bt_sensor_sample_t *sample, void *context)
{
    test_sink_t *sink = (test_sink_t *)context;

    if (sink->sample_count < TEST_SAMPLE_CAPACITY) {
        sink->samples[sink->sample_count++] = *sample;
    }
}

static void test_event(uint8_t hub_id,
                       const bt_can_event_t *event,
                       void *context)
{
    test_sink_t *sink = (test_sink_t *)context;
    (void)hub_id;
    (void)event;
    ++sink->event_count;
}

static void init_fixture(bt_main_controller_t *controller, test_sink_t *sink)
{
    memset(sink, 0, sizeof(*sink));
    bt_controller_init(controller, BT_CONTROLLER_ALL_HUBS_MASK, 0U,
                       test_tx, test_sample, test_event, sink);
    bt_controller_seed_sequences(controller, 100U);
}

static void ingest_heartbeat(bt_main_controller_t *controller,
                             uint8_t hub_id,
                             uint8_t online_mask,
                             uint32_t now_ms)
{
    bt_can_heartbeat_t heartbeat = {0};
    bt_can_frame_t frame = {0};

    heartbeat.firmware_major = 1U;
    heartbeat.firmware_minor = 0U;
    heartbeat.online_mask = online_mask;
    CHECK(bt_can_pack_accuracy(3U, 3U, 3U, &heartbeat.packed_accuracy) == BT_CAN_OK);
    heartbeat.flags = BT_CAN_HEARTBEAT_SYNCED | BT_CAN_HEARTBEAT_CONFIG_VALID;
    CHECK(bt_can_pack_heartbeat(hub_id, &heartbeat, &frame) == BT_CAN_OK);
    CHECK(bt_controller_ingest(controller, &frame, now_ms) == BT_CONTROLLER_OK);
}

static void ingest_invalid_configuration_heartbeat(
    bt_main_controller_t *controller,
    uint8_t hub_id,
    uint8_t online_mask,
    uint32_t now_ms)
{
    bt_can_heartbeat_t heartbeat = {0};
    bt_can_frame_t frame = {0};

    heartbeat.firmware_major = 1U;
    heartbeat.firmware_minor = 0U;
    heartbeat.online_mask = online_mask;
    CHECK(bt_can_pack_accuracy(3U, 3U, 3U,
                               &heartbeat.packed_accuracy) == BT_CAN_OK);
    heartbeat.flags = BT_CAN_HEARTBEAT_SYNCED;
    CHECK(bt_can_pack_heartbeat(hub_id, &heartbeat, &frame) == BT_CAN_OK);
    CHECK(bt_controller_ingest(controller, &frame, now_ms) == BT_CONTROLLER_OK);
}

static void make_all_ready(bt_main_controller_t *controller, uint32_t now_ms)
{
    uint8_t hub_id;

    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        ingest_heartbeat(controller, hub_id, 0x07U, now_ms);
    }
    CHECK(controller->state == BT_CONTROLLER_READY);
    CHECK(controller->online_hub_mask == BT_CONTROLLER_ALL_HUBS_MASK);
    CHECK(controller->sensors_online == 12U);
}

static void ingest_ack(bt_main_controller_t *controller,
                       uint8_t hub_id,
                       uint8_t kind,
                       uint8_t result,
                       uint16_t sequence,
                       uint32_t context,
                       uint32_t now_ms)
{
    bt_can_ack_t ack = {0};
    bt_can_frame_t frame = {0};

    ack.command_kind = kind;
    ack.result = result;
    ack.command_sequence = sequence;
    ack.context = context;
    CHECK(bt_can_pack_ack(hub_id, &ack, &frame) == BT_CAN_OK);
    CHECK(bt_controller_ingest(controller, &frame, now_ms) == BT_CONTROLLER_OK);
}

static void acknowledge_all(bt_main_controller_t *controller,
                            uint8_t kind,
                            uint16_t sequence,
                            uint32_t context,
                            uint32_t now_ms)
{
    uint8_t hub_id;

    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        ingest_ack(controller, hub_id, kind, BT_CAN_ACK_OK,
                   sequence, context, now_ms);
    }
}

static void activate_session(bt_main_controller_t *controller,
                             test_sink_t *sink,
                             uint32_t session_id,
                             uint32_t now_ms)
{
    bt_can_start_t start = {0};
    bt_can_sync_t sync = {0};
    uint16_t start_sequence;

    CHECK(bt_controller_start_session(controller, session_id, false, now_ms) ==
          BT_CONTROLLER_OK);
    CHECK(controller->state == BT_CONTROLLER_ARMING);
    CHECK(sink->tx_count > 0U);
    CHECK(bt_can_unpack_start(&sink->tx[sink->tx_count - 1U], &start) == BT_CAN_OK);
    start_sequence = start.command_sequence;
    acknowledge_all(controller, BT_CAN_ID_START, start_sequence,
                    session_id, now_ms + 1U);
    CHECK(controller->activation_pending);
    CHECK(controller->state == BT_CONTROLLER_ARMING);

    bt_controller_tick(controller, now_ms + 2U);
    CHECK(controller->state == BT_CONTROLLER_RECORDING);
    CHECK(bt_can_unpack_sync(&sink->tx[sink->tx_count - 2U], &sync) == BT_CAN_OK ||
          bt_can_unpack_sync(&sink->tx[sink->tx_count - 1U], &sync) == BT_CAN_OK);
    CHECK(sync.flags == (BT_CAN_SYNC_TIME_VALID | BT_CAN_SYNC_SESSION_ACTIVE |
                         BT_CAN_SYNC_DISCONTINUITY));
    CHECK(sync.main_time_ms == now_ms + 2U);
}

static void ingest_sensor_status(bt_main_controller_t *controller,
                                 uint8_t hub_id,
                                 uint8_t port_id,
                                 uint16_t counter,
                                 uint8_t flags,
                                 uint32_t now_ms)
{
    bt_can_sensor_status_t status = {0};
    bt_can_frame_t frame = {0};

    status.sample_counter = counter;
    status.accel_accuracy = 3U;
    status.gyro_accuracy = 2U;
    status.mag_accuracy = 1U;
    status.flags = flags;
    CHECK(bt_can_pack_sensor_status(hub_id, port_id, &status, &frame) == BT_CAN_OK);
    CHECK(bt_controller_ingest(controller, &frame, now_ms) == BT_CONTROLLER_OK);
}

static void ingest_vector(bt_main_controller_t *controller,
                          uint8_t hub_id,
                          uint8_t port_id,
                          uint8_t type,
                          uint16_t counter,
                          int16_t base,
                          uint32_t now_ms)
{
    bt_can_vector_t vector = {0};
    bt_can_frame_t frame = {0};

    vector.x = base;
    vector.y = (int16_t)(base + 1);
    vector.z = (int16_t)(base + 2);
    vector.sample_counter = counter;
    CHECK(bt_can_pack_vector(hub_id, port_id, type, &vector, &frame) == BT_CAN_OK);
    CHECK(bt_controller_ingest(controller, &frame, now_ms) == BT_CONTROLLER_OK);
}

static void test_discovery_and_session(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    bt_can_stop_t stop = {0};
    uint16_t stop_sequence;

    init_fixture(&controller, &sink);
    CHECK(!bt_controller_can_start(&controller, false));
    make_all_ready(&controller, 10U);
    CHECK(bt_controller_can_start(&controller, false));

    activate_session(&controller, &sink, 0x12345678UL, 20U);
    CHECK(controller.session_id == 0x12345678UL);
    CHECK(controller.epoch_valid_hub_mask == BT_CONTROLLER_ALL_HUBS_MASK);

    ingest_sensor_status(&controller, 0U, 0U, 0U,
                         BT_CAN_SENSOR_ONLINE | BT_CAN_SENSOR_TIMING_ESTIMATED,
                         23U);
    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_ACCELEROMETER, 0U, 100, 24U);
    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_GYROSCOPE, 0U, 200, 24U);
    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_MAGNETOMETER, 0U, 300, 25U);
    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_ACCELEROMETER, 1U, 110, 34U);
    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_GYROSCOPE, 1U, 210, 34U);
    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_ACCELEROMETER, 2U, 120, 44U);

    CHECK(sink.sample_count == 1U);
    CHECK(sink.samples[0].global_sensor_id == 0U);
    CHECK(sink.samples[0].sample_counter == 0U);
    CHECK(sink.samples[0].timestamp_us == controller.activation_main_time_us);
    CHECK(sink.samples[0].accel_mg[0] == 100);
    CHECK(sink.samples[0].gyro_cdeg_s[0] == 200);
    CHECK(sink.samples[0].mag_dut[0] == 300);
    CHECK(sink.samples[0].accuracy == 1U);
    CHECK((sink.samples[0].validity_flags & BT_SAMPLE_VALID_MAGNETOMETER) != 0U);
    CHECK((sink.samples[0].validity_flags & BT_SAMPLE_TIMING_ESTIMATED) != 0U);
    CHECK(controller.session_degraded);

    CHECK(bt_controller_stop_session(&controller, 100U) == BT_CONTROLLER_OK);
    CHECK(controller.state == BT_CONTROLLER_STOPPING);
    CHECK(bt_can_unpack_stop(&sink.tx[sink.tx_count - 1U], &stop) == BT_CAN_OK);
    stop_sequence = stop.command_sequence;
    acknowledge_all(&controller, BT_CAN_ID_STOP, stop_sequence,
                    0x12345678UL, 101U);
    CHECK(controller.state == BT_CONTROLLER_READY);
    CHECK(controller.session_id == 0U);
}

static void test_anchor_validation(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    bt_can_anchor_t anchor = {0};
    bt_can_frame_t frame = {0};

    init_fixture(&controller, &sink);
    make_all_ready(&controller, 5U);
    activate_session(&controller, &sink, 77U, 10U);

    anchor.sample_counter = 0U;
    anchor.local_time_us = 1000U;
    anchor.sync_sequence = controller.activation_sync_sequence;
    CHECK(bt_can_pack_anchor(0U, &anchor, &frame) == BT_CAN_OK);
    CHECK(bt_controller_ingest(&controller, &frame, 12U) == BT_CONTROLLER_OK);
    CHECK(controller.diagnostics.anchor_valid == 1U);

    bt_controller_tick(&controller, 112U);
    anchor.sample_counter = 10U;
    anchor.local_time_us = 101000U;
    anchor.sync_sequence = (uint16_t)(controller.activation_sync_sequence + 1U);
    CHECK(bt_can_pack_anchor(0U, &anchor, &frame) == BT_CAN_OK);
    CHECK(bt_controller_ingest(&controller, &frame, 112U) == BT_CONTROLLER_OK);
    CHECK(controller.diagnostics.anchor_valid == 2U);
    CHECK(controller.hubs[0].last_anchor_residual_us == 0);

    anchor.sample_counter = 20U;
    anchor.local_time_us = 201000U;
    anchor.sync_sequence = (uint16_t)(controller.activation_sync_sequence + 2U);
    CHECK(bt_can_pack_anchor(0U, &anchor, &frame) == BT_CAN_OK);
    CHECK(bt_controller_ingest(&controller, &frame, 212U) == BT_CONTROLLER_OK);
    CHECK(controller.diagnostics.anchor_invalid == 1U);
    CHECK(controller.session_degraded);
}

static void test_start_timeout_cancels_armed_hub(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    bt_can_start_t start = {0};
    bt_can_stop_t stop = {0};

    init_fixture(&controller, &sink);
    make_all_ready(&controller, 1U);
    CHECK(bt_controller_start_session(&controller, 9U, false, 10U) == BT_CONTROLLER_OK);
    CHECK(bt_can_unpack_start(&sink.tx[sink.tx_count - 1U], &start) == BT_CAN_OK);
    ingest_ack(&controller, 0U, BT_CAN_ID_START, BT_CAN_ACK_OK,
               start.command_sequence, 9U, 20U);

    bt_controller_tick(&controller, 2011U);
    CHECK(controller.state == BT_CONTROLLER_CANCELING_START);
    CHECK(controller.command.kind == BT_CAN_ID_STOP);
    CHECK(controller.command.expected_mask == BT_CONTROLLER_ALL_HUBS_MASK);
    CHECK(bt_can_unpack_stop(&controller.command.frame, &stop) == BT_CAN_OK);
    ingest_ack(&controller, 0U, BT_CAN_ID_STOP, BT_CAN_ACK_OK,
               stop.command_sequence, 9U, 2012U);
    ingest_ack(&controller, 1U, BT_CAN_ID_STOP, BT_CAN_ACK_CONFLICT,
               stop.command_sequence, 0U, 2012U);
    ingest_ack(&controller, 2U, BT_CAN_ID_STOP, BT_CAN_ACK_CONFLICT,
               stop.command_sequence, 0U, 2012U);
    ingest_ack(&controller, 3U, BT_CAN_ID_STOP, BT_CAN_ACK_CONFLICT,
               stop.command_sequence, 0U, 2012U);
    CHECK(controller.state == BT_CONTROLLER_READY);
    CHECK(controller.session_id == 0U);
}

static void test_start_timeout_without_acks_still_broadcasts_stop(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    bt_can_stop_t stop = {0};
    uint8_t hub_id;

    init_fixture(&controller, &sink);
    make_all_ready(&controller, 1U);
    CHECK(bt_controller_start_session(&controller, 10U, false, 10U) ==
          BT_CONTROLLER_OK);

    bt_controller_tick(&controller, 2011U);
    CHECK(controller.state == BT_CONTROLLER_CANCELING_START);
    CHECK(controller.command.kind == BT_CAN_ID_STOP);
    CHECK(controller.command.expected_mask == BT_CONTROLLER_ALL_HUBS_MASK);
    CHECK(bt_can_unpack_stop(&controller.command.frame, &stop) == BT_CAN_OK);
    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        ingest_ack(&controller, hub_id, BT_CAN_ID_STOP, BT_CAN_ACK_CONFLICT,
                   stop.command_sequence, 0U, 2012U);
    }
    CHECK(controller.state == BT_CONTROLLER_READY);
}

static void test_transport_failure_is_rate_limited(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    uint32_t failures;

    init_fixture(&controller, &sink);
    sink.reject_tx = true;
    bt_controller_tick(&controller, 0U);
    failures = controller.diagnostics.tx_failures;
    CHECK(failures == 2U);
    CHECK(controller.next_sync_due_ms == BT_CONTROLLER_SYNC_PERIOD_MS);
    CHECK(controller.next_status_due_ms == BT_CONTROLLER_DISCOVERY_REQUEST_MS);

    bt_controller_tick(&controller, 1U);
    CHECK(controller.diagnostics.tx_failures == failures);
}

static void test_status_ack_tracking(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    uint8_t hub_id;

    init_fixture(&controller, &sink);
    bt_controller_tick(&controller, 0U);
    CHECK(controller.status_sequence == 101U);
    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        ingest_ack(&controller, hub_id, BT_CAN_ID_STATUS_REQUEST, BT_CAN_ACK_OK,
                   controller.status_sequence,
                   BT_CAN_STATUS_SEND_HEARTBEAT | BT_CAN_STATUS_SEND_SENSOR_STATUS,
                   1U);
    }
    CHECK(controller.diagnostics.status_acks == BT_CAN_HUB_COUNT);
    CHECK(controller.diagnostics.status_ack_failures == 0U);
    CHECK(controller.diagnostics.ack_unexpected == 0U);

    ingest_ack(&controller, 0U, BT_CAN_ID_STATUS_REQUEST, BT_CAN_ACK_OK,
               controller.status_sequence,
               BT_CAN_STATUS_SEND_HEARTBEAT | BT_CAN_STATUS_SEND_SENSOR_STATUS,
               2U);
    CHECK(controller.diagnostics.ack_duplicates == 1U);

    bt_controller_tick(&controller, BT_CONTROLLER_DISCOVERY_REQUEST_MS);
    ingest_ack(&controller, 0U, BT_CAN_ID_STATUS_REQUEST, BT_CAN_ACK_CONFLICT,
               controller.status_sequence, 0U,
               BT_CONTROLLER_DISCOVERY_REQUEST_MS + 1U);
    CHECK(controller.diagnostics.status_ack_failures == 1U);
}

static void test_degraded_start_policy(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    uint8_t hub_id;

    init_fixture(&controller, &sink);
    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        ingest_heartbeat(&controller, hub_id, 0x03U, 5U);
    }
    CHECK(controller.state == BT_CONTROLLER_DISCOVERING);
    CHECK(!bt_controller_can_start(&controller, false));
    CHECK(bt_controller_can_start(&controller, true));
    CHECK(bt_controller_start_session(&controller, 123U, false, 10U) ==
          BT_CONTROLLER_E_SENSORS_MISSING);
    CHECK(bt_controller_start_session(&controller, 123U, true, 10U) ==
          BT_CONTROLLER_OK);
    CHECK(controller.session_degraded);
}

static void test_invalid_configuration_blocks_start(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    uint8_t hub_id;

    init_fixture(&controller, &sink);
    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        if (hub_id == 2U) {
            ingest_invalid_configuration_heartbeat(&controller, hub_id,
                                                   0x07U, 1U);
        } else {
            ingest_heartbeat(&controller, hub_id, 0x07U, 1U);
        }
    }
    CHECK(controller.online_hub_mask == BT_CONTROLLER_ALL_HUBS_MASK);
    CHECK(controller.configuration_valid_hub_mask == 0x0BU);
    CHECK(controller.state == BT_CONTROLLER_DISCOVERING);
    CHECK(!bt_controller_can_start(&controller, false));
    CHECK(!bt_controller_can_start(&controller, true));
    CHECK(bt_controller_start_session(&controller, 124U, true, 10U) ==
          BT_CONTROLLER_E_CONFIGURATION);
}

static void test_gap_and_boot_epoch(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    bt_can_event_t event = {0};
    bt_can_frame_t frame = {0};

    init_fixture(&controller, &sink);
    make_all_ready(&controller, 1U);
    activate_session(&controller, &sink, 55U, 10U);

    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_ACCELEROMETER, 0U, 1, 20U);
    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_ACCELEROMETER, 3U, 2, 50U);
    CHECK(controller.diagnostics.vector_missing_reports == 2U);

    event.event_code = BT_CAN_EVENT_HUB_BOOT_RESET_CAUSE;
    event.port_id = BT_CAN_EVENT_HUB_PORT;
    event.severity = BT_CAN_SEVERITY_INFO;
    event.flags = BT_CAN_EVENT_STATE_ENTERED | BT_CAN_EVENT_LATCHED;
    CHECK(bt_can_pack_event(0U, &event, &frame) == BT_CAN_OK);
    CHECK(bt_controller_ingest(&controller, &frame, 60U) == BT_CONTROLLER_OK);
    CHECK((controller.epoch_valid_hub_mask & 0x01U) == 0U);
    CHECK(controller.diagnostics.hub_boots_during_session == 1U);
    CHECK(controller.session_degraded);
    CHECK(sink.event_count == 1U);

    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_GYROSCOPE, 4U, 3, 70U);
    CHECK(controller.diagnostics.frames_wrong_epoch == 1U);
}

static void test_sync_timeline_and_heartbeat_timeout(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    bt_can_sync_t sync = {0};
    uint16_t activation_sequence;
    uint32_t activation_time;

    init_fixture(&controller, &sink);
    make_all_ready(&controller, 1U);
    activate_session(&controller, &sink, 81U, 10U);
    activation_sequence = controller.activation_sync_sequence;
    activation_time = controller.activation_main_time_ms;

    bt_controller_tick(&controller, 112U);
    CHECK(bt_can_unpack_sync(&sink.tx[sink.tx_count - 1U], &sync) == BT_CAN_OK);
    CHECK(sync.sync_sequence == (uint16_t)(activation_sequence + 1U));
    CHECK(sync.main_time_ms == activation_time + BT_CONTROLLER_SYNC_PERIOD_MS);
    CHECK(sync.flags == (BT_CAN_SYNC_TIME_VALID | BT_CAN_SYNC_SESSION_ACTIVE));

    bt_controller_tick(&controller, 2602U);
    CHECK(controller.online_hub_mask == 0U);
    CHECK(controller.state == BT_CONTROLLER_RECORDING);
    CHECK(controller.session_degraded);
}

static void test_counter_rollover(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    bt_controller_sensor_state_t *sensor;

    init_fixture(&controller, &sink);
    make_all_ready(&controller, 1U);
    activate_session(&controller, &sink, 91U, 10U);

    controller.hub_slot_seen[0] = true;
    controller.hub_latest_slot[0] = 65534ULL;
    sensor = &controller.sensors[0];
    sensor->streams[BT_CAN_SENSOR_ACCELEROMETER].seen = true;
    sensor->streams[BT_CAN_SENSOR_ACCELEROMETER].counter = 65534U;
    sensor->streams[BT_CAN_SENSOR_GYROSCOPE].seen = true;
    sensor->streams[BT_CAN_SENSOR_GYROSCOPE].counter = 65534U;

    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_ACCELEROMETER,
                  65535U, 10, 20U);
    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_GYROSCOPE,
                  65535U, 20, 20U);
    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_ACCELEROMETER,
                  0U, 11, 30U);
    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_GYROSCOPE,
                  0U, 21, 30U);
    ingest_vector(&controller, 0U, 0U, BT_CAN_SENSOR_ACCELEROMETER,
                  1U, 12, 40U);

    CHECK(sink.sample_count == 1U);
    CHECK(sink.samples[0].sample_counter == 65535U);
    CHECK(sink.samples[0].timestamp_us ==
          controller.activation_main_time_us + 65535ULL * 10000ULL);
    CHECK(controller.hub_latest_slot[0] == 65537ULL);
    CHECK(controller.diagnostics.vector_out_of_order == 0U);
}

static void test_rejected_start_cancels_successful_hubs(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;
    bt_can_start_t start = {0};
    uint8_t hub_id;

    init_fixture(&controller, &sink);
    make_all_ready(&controller, 1U);
    CHECK(bt_controller_start_session(&controller, 101U, false, 10U) ==
          BT_CONTROLLER_OK);
    CHECK(bt_can_unpack_start(&sink.tx[sink.tx_count - 1U], &start) == BT_CAN_OK);

    ingest_ack(&controller, 0U, BT_CAN_ID_START, BT_CAN_ACK_BUSY,
               start.command_sequence, 0x07U, 11U);
    for (hub_id = 1U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        ingest_ack(&controller, hub_id, BT_CAN_ID_START, BT_CAN_ACK_OK,
                   start.command_sequence, 101U, 11U);
    }
    CHECK(controller.state == BT_CONTROLLER_CANCELING_START);
    CHECK(controller.command.kind == BT_CAN_ID_STOP);
    CHECK(controller.command.expected_mask == BT_CONTROLLER_ALL_HUBS_MASK);
}

static void test_one_hub_commissioning_mode(void)
{
    bt_main_controller_t controller;
    test_sink_t sink;

    memset(&sink, 0, sizeof(sink));
    bt_controller_init(&controller, 0x01U, 0U,
                       test_tx, test_sample, test_event, &sink);
    ingest_invalid_configuration_heartbeat(&controller, 0U, 0x06U, 1U);
    CHECK(bt_controller_start_session(&controller, 501U, true, 10U) ==
          BT_CONTROLLER_E_CONFIGURATION);
    bt_controller_set_commissioning_mode(&controller, true);
    CHECK(bt_controller_start_session(&controller, 501U, true, 11U) ==
          BT_CONTROLLER_OK);
    CHECK(controller.required_hub_mask == 0x01U);
    CHECK(controller.command.expected_mask == 0x01U);
}

int main(void)
{
    test_discovery_and_session();
    test_anchor_validation();
    test_start_timeout_cancels_armed_hub();
    test_start_timeout_without_acks_still_broadcasts_stop();
    test_transport_failure_is_rate_limited();
    test_status_ack_tracking();
    test_degraded_start_policy();
    test_invalid_configuration_blocks_start();
    test_gap_and_boot_epoch();
    test_sync_timeline_and_heartbeat_timeout();
    test_counter_rollover();
    test_rejected_start_cancels_successful_hubs();
    test_one_hub_commissioning_mode();

    if (g_failures != 0UL) {
        printf("%lu of %lu controller checks failed.\n", g_failures, g_checks);
        return 1;
    }
    printf("All %lu BreathTrack controller checks passed.\n", g_checks);
    return 0;
}
