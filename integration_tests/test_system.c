#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "breathtrack_can.h"
#include "controller_core.h"
#include "hub_core.h"

#define SYSTEM_TX_CAPACITY 32U
#define SYSTEM_SAMPLE_CAPACITY 64U

static unsigned long g_checks = 0UL;
static unsigned long g_failures = 0UL;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++g_checks;                                                             \
        if (!(condition)) {                                                     \
            ++g_failures;                                                       \
            (void)printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        }                                                                       \
    } while (0)

typedef struct {
    bt_main_controller_t controller;
    bt_hub_core_t hubs[BT_CAN_HUB_COUNT];
    bt_can_frame_t controller_tx[SYSTEM_TX_CAPACITY];
    bt_sensor_sample_t samples[SYSTEM_SAMPLE_CAPACITY];
    uint8_t controller_tx_count;
    uint8_t sample_count;
    uint32_t event_count;
    uint32_t now_ms;
    uint32_t local_offset_us[BT_CAN_HUB_COUNT];
} system_fixture_t;

static bool capture_controller_tx(const bt_can_frame_t *frame, void *context)
{
    system_fixture_t *fixture = (system_fixture_t *)context;

    if (fixture->controller_tx_count >= SYSTEM_TX_CAPACITY) {
        return false;
    }
    fixture->controller_tx[fixture->controller_tx_count++] = *frame;
    return true;
}

static void capture_sample(const bt_sensor_sample_t *sample, void *context)
{
    system_fixture_t *fixture = (system_fixture_t *)context;

    if (fixture->sample_count < SYSTEM_SAMPLE_CAPACITY) {
        fixture->samples[fixture->sample_count++] = *sample;
    }
}

static void capture_event(uint8_t hub_id,
                          const bt_can_event_t *event,
                          void *context)
{
    system_fixture_t *fixture = (system_fixture_t *)context;

    (void)hub_id;
    (void)event;
    ++fixture->event_count;
}

static void initialize_fixture(system_fixture_t *fixture)
{
    const uint8_t accuracy[3] = {3U, 3U, 3U};
    uint8_t hub_id;

    memset(fixture, 0, sizeof(*fixture));
    bt_controller_init(&fixture->controller, BT_CONTROLLER_ALL_HUBS_MASK, 0U,
                       capture_controller_tx, capture_sample, capture_event,
                       fixture);
    bt_controller_seed_sequences(&fixture->controller, 100U);

    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        uint8_t port_id;

        fixture->local_offset_us[hub_id] = (uint32_t)hub_id * 250U;
        bt_hub_core_init(&fixture->hubs[hub_id], hub_id, 1U, 1U, false,
                         true, 0U);
        for (port_id = 0U; port_id < BT_CAN_PORT_COUNT; ++port_id) {
            bt_hub_core_update_port(&fixture->hubs[hub_id], port_id,
                                    true, false, false, accuracy,
                                    0U, 0U, 0U);
        }
    }
}

static void deliver_controller_frames(system_fixture_t *fixture)
{
    uint8_t frame_index;

    for (frame_index = 0U;
         frame_index < fixture->controller_tx_count;
         ++frame_index) {
        uint8_t hub_id;

        for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
            const uint32_t receive_local_us =
                fixture->now_ms * 1000UL + fixture->local_offset_us[hub_id];
            const bt_hub_result_t result = bt_hub_core_ingest_can(
                &fixture->hubs[hub_id],
                &fixture->controller_tx[frame_index],
                receive_local_us,
                fixture->now_ms);

            CHECK((result == BT_HUB_OK) || (result == BT_HUB_E_PROTOCOL));
        }
    }
    fixture->controller_tx_count = 0U;
}

static void deliver_hub_frames(system_fixture_t *fixture)
{
    uint8_t hub_id;

    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        bt_can_frame_t frame;

        while (bt_hub_core_tx_peek(&fixture->hubs[hub_id], &frame)) {
            CHECK(bt_controller_ingest(&fixture->controller, &frame,
                                       fixture->now_ms) == BT_CONTROLLER_OK);
            bt_hub_core_tx_commit(&fixture->hubs[hub_id]);
        }
    }
}

static void tick_hubs(system_fixture_t *fixture, bool transport_idle)
{
    uint8_t hub_id;

    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        const uint32_t local_us =
            fixture->now_ms * 1000UL + fixture->local_offset_us[hub_id];
        bt_hub_core_tick(&fixture->hubs[hub_id], fixture->now_ms,
                         local_us, transport_idle);
    }
}

static void test_four_hub_recording_round_trip(void)
{
    system_fixture_t fixture;
    uint8_t hub_id;

    initialize_fixture(&fixture);

    /* Initial hub ticks publish boot epochs and complete health snapshots. */
    tick_hubs(&fixture, true);
    deliver_hub_frames(&fixture);
    CHECK(fixture.event_count == BT_CAN_HUB_COUNT);
    CHECK(fixture.controller.state == BT_CONTROLLER_READY);
    CHECK(fixture.controller.online_hub_mask == BT_CONTROLLER_ALL_HUBS_MASK);
    CHECK(fixture.controller.sensors_online == 12U);

    fixture.now_ms = 10U;
    CHECK(bt_controller_start_session(&fixture.controller, 0x12345678UL,
                                      false, fixture.now_ms) ==
          BT_CONTROLLER_OK);
    deliver_controller_frames(&fixture);
    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        CHECK(fixture.hubs[hub_id].state == BT_HUB_STATE_ARMED);
    }
    deliver_hub_frames(&fixture);
    CHECK(fixture.controller.activation_pending);

    /* The next controller tick emits the common discontinuity/activation sync. */
    bt_controller_tick(&fixture.controller, fixture.now_ms);
    CHECK(fixture.controller.state == BT_CONTROLLER_RECORDING);
    deliver_controller_frames(&fixture);
    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        CHECK(fixture.hubs[hub_id].state == BT_HUB_STATE_RECORDING);
        CHECK(fixture.hubs[hub_id].synced);
    }
    deliver_hub_frames(&fixture);
    CHECK(fixture.controller.diagnostics.anchor_valid == BT_CAN_HUB_COUNT);

    /* Feed one complete profile-0 slot for all twelve logical sensors. */
    fixture.now_ms = 11U;
    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        uint8_t port_id;
        const uint32_t measurement_us = fixture.hubs[hub_id].activation_local_us;

        for (port_id = 0U; port_id < BT_CAN_PORT_COUNT; ++port_id) {
            const int16_t base =
                (int16_t)(1000 + (int16_t)hub_id * 100 + (int16_t)port_id * 10);

            CHECK(bt_hub_core_ingest_measurement(
                      &fixture.hubs[hub_id], port_id,
                      BT_CAN_SENSOR_ACCELEROMETER,
                      base, (int16_t)(base + 1), (int16_t)(base + 2),
                      3U, measurement_us, fixture.now_ms, true, false) ==
                  BT_HUB_OK);
            CHECK(bt_hub_core_ingest_measurement(
                      &fixture.hubs[hub_id], port_id,
                      BT_CAN_SENSOR_GYROSCOPE,
                      (int16_t)(base + 100), (int16_t)(base + 101),
                      (int16_t)(base + 102), 2U, measurement_us,
                      fixture.now_ms, true, false) == BT_HUB_OK);
            CHECK(bt_hub_core_ingest_measurement(
                      &fixture.hubs[hub_id], port_id,
                      BT_CAN_SENSOR_MAGNETOMETER,
                      (int16_t)(base + 200), (int16_t)(base + 201),
                      (int16_t)(base + 202), 1U, measurement_us,
                      fixture.now_ms, true, false) == BT_HUB_OK);
        }
    }
    deliver_hub_frames(&fixture);

    /* Buckets wait briefly for optional magnetometer data before emission. */
    fixture.now_ms = 42U;
    bt_controller_tick(&fixture.controller, fixture.now_ms);
    CHECK(fixture.sample_count == 12U);
    CHECK(fixture.controller.diagnostics.samples_emitted == 12U);
    for (hub_id = 0U; hub_id < fixture.sample_count; ++hub_id) {
        const bt_sensor_sample_t *sample = &fixture.samples[hub_id];

        CHECK(sample->global_sensor_id == hub_id);
        CHECK(sample->hub_id == (uint8_t)(hub_id / BT_CAN_PORT_COUNT));
        CHECK(sample->port_id == (uint8_t)(hub_id % BT_CAN_PORT_COUNT));
        CHECK(sample->sample_counter == 0U);
        CHECK(sample->timestamp_us == 10000ULL);
        /* Vector frames carry no accuracy bits, so the aggregate uses the
         * latest sensor-status snapshot (3 at activation in this fixture). */
        CHECK(sample->accuracy == 3U);
        CHECK((sample->validity_flags & BT_SAMPLE_VALID_ACCELEROMETER) != 0U);
        CHECK((sample->validity_flags & BT_SAMPLE_VALID_GYROSCOPE) != 0U);
        CHECK((sample->validity_flags & BT_SAMPLE_VALID_MAGNETOMETER) != 0U);
        CHECK((sample->validity_flags & BT_SAMPLE_SENSOR_ONLINE) != 0U);
        CHECK((sample->validity_flags & BT_SAMPLE_HUB_SYNCED) != 0U);
    }

    /* A later beacon must retain zero anchor residual for every simulated hub. */
    fixture.now_ms = 110U;
    bt_controller_tick(&fixture.controller, fixture.now_ms);
    deliver_controller_frames(&fixture);
    deliver_hub_frames(&fixture);
    CHECK(fixture.controller.diagnostics.anchor_valid ==
          (2U * BT_CAN_HUB_COUNT));
    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        CHECK(fixture.controller.hubs[hub_id].last_anchor_residual_us == 0);
    }

    /* Stop must not complete until every hub has drained and ACKed. */
    fixture.now_ms = 120U;
    CHECK(bt_controller_stop_session(&fixture.controller, fixture.now_ms) ==
          BT_CONTROLLER_OK);
    deliver_controller_frames(&fixture);
    CHECK(fixture.controller.state == BT_CONTROLLER_STOPPING);
    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        CHECK(fixture.hubs[hub_id].state == BT_HUB_STATE_DRAINING);
    }
    deliver_hub_frames(&fixture);
    CHECK(fixture.controller.state == BT_CONTROLLER_STOPPING);

    tick_hubs(&fixture, true);
    deliver_hub_frames(&fixture);
    CHECK(fixture.controller.state == BT_CONTROLLER_READY);
    CHECK(fixture.controller.session_id == 0U);
    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        CHECK(fixture.hubs[hub_id].state == BT_HUB_STATE_IDLE);
        CHECK(fixture.hubs[hub_id].session_id == 0U);
    }
}

int main(void)
{
    test_four_hub_recording_round_trip();

    if (g_failures != 0UL) {
        (void)printf("%lu of %lu integration checks failed.\n",
                     g_failures, g_checks);
        return 1;
    }
    (void)printf("All %lu BreathTrack system integration checks passed.\n",
                 g_checks);
    return 0;
}
