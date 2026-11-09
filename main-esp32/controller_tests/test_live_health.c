#include <stdio.h>
#include <string.h>

#include "live_health.h"
#include "network_status.h"

static unsigned checks;
static unsigned failures;
#define CHECK(condition) do { \
    ++checks; \
    if (!(condition)) { \
        ++failures; \
        printf("FAIL line %d: %s\n", __LINE__, #condition); \
    } \
} while (0)

static void fixture(bt_main_controller_t *controller, bt_live_health_t *health,
                     uint32_t now_ms)
{
    uint8_t hub;
    memset(controller, 0, sizeof(*controller));
    bt_live_health_init(health);
    controller->required_hub_mask = 0x07U;
    controller->online_hub_mask = 0x0FU;
    controller->session_id = 7U;
    controller->state = BT_CONTROLLER_RECORDING;
    for (hub = 0U; hub < BT_CAN_HUB_COUNT; ++hub) {
        controller->hubs[hub].seen = true;
        controller->hubs[hub].last_heartbeat_ms = now_ms;
        controller->hubs[hub].online_mask = 0x07U;
    }
    controller->hubs[2].online_mask = 0x06U;
}

static void publish(bt_live_health_t *health, uint8_t sensor,
                     uint32_t session_id, uint32_t now_ms)
{
    bt_sensor_sample_t sample = {0};
    sample.global_sensor_id = sensor;
    sample.hub_id = sensor / BT_CAN_PORT_COUNT;
    sample.port_id = sensor % BT_CAN_PORT_COUNT;
    sample.validity_flags = BT_SAMPLE_VALID_ACCELEROMETER | BT_SAMPLE_VALID_GYROSCOPE;
    bt_live_health_note_sample(health, &sample, session_id, now_ms);
}

static void test_counts_and_freshness(void)
{
    bt_main_controller_t controller;
    bt_live_health_t health;
    bt_live_health_snapshot_t snapshot;
    fixture(&controller, &health, 1000U);
    publish(&health, 0U, 7U, 1000U);
    publish(&health, 4U, 7U, 1000U);
    publish(&health, 8U, 7U, 1000U);
    publish(&health, 10U, 7U, 1000U); /* Unselected fourth hub must not count. */
    bt_live_health_snapshot(&health, &controller, true, 1000U, &snapshot);
    CHECK(snapshot.hubs_expected == 3U);
    CHECK(snapshot.hubs_online == 3U);
    CHECK(snapshot.sensors_expected == 9U);
    CHECK(snapshot.sensors_online == 8U);
    CHECK(snapshot.sensors_receiving == 3U);
    CHECK(snapshot.sensors_online_per_hub[2] == 2U);
    CHECK(snapshot.sensors_receiving_per_hub[3] == 0U);

    bt_live_health_snapshot(&health, &controller, true, 1500U, &snapshot);
    CHECK(snapshot.sensors_receiving == 3U);
    bt_live_health_snapshot(&health, &controller, true, 1501U, &snapshot);
    CHECK(snapshot.sensors_receiving == 0U);
    CHECK(snapshot.sensors_online == 8U);

    controller.hubs[0].online_mask = 0x06U;
    bt_live_health_snapshot(&health, &controller, true, 1001U, &snapshot);
    CHECK(snapshot.sensors_online == 7U);
    CHECK(snapshot.sensors_receiving == 2U);
    controller.state = BT_CONTROLLER_STOPPING;
    bt_live_health_snapshot(&health, &controller, true, 1001U, &snapshot);
    CHECK(snapshot.sensors_receiving == 0U);

    controller.state = BT_CONTROLLER_RECORDING;
    bt_live_health_snapshot(&health, &controller, false, 1001U, &snapshot);
    CHECK(snapshot.hubs_online == 0U);
    CHECK(snapshot.sensors_online == 0U);
    CHECK(snapshot.sensors_receiving == 0U);
    CHECK(snapshot.sensors_expected == 9U);
    bt_live_health_snapshot(&health, &controller, true, 3501U, &snapshot);
    CHECK(snapshot.hubs_online == 0U); /* Expired heartbeat despite cached mask. */
    CHECK(snapshot.sensors_online == 0U);
}

static void test_sessions_and_invalid_samples(void)
{
    bt_main_controller_t controller;
    bt_live_health_t health;
    bt_live_health_snapshot_t snapshot;
    bt_sensor_sample_t sample = {0};
    fixture(&controller, &health, 0U);
    publish(&health, 0U, 7U, 0U);
    bt_live_health_snapshot(&health, &controller, true, 0U, &snapshot);
    CHECK(snapshot.sensors_receiving == 1U); /* Millisecond zero is a valid time. */
    controller.session_id = 8U;
    bt_live_health_snapshot(&health, &controller, true, 1U, &snapshot);
    CHECK(snapshot.sensors_receiving == 0U);
    publish(&health, 4U, 8U, 1U);
    bt_live_health_snapshot(&health, &controller, true, 1U, &snapshot);
    CHECK(snapshot.sensors_receiving == 1U);
    CHECK(snapshot.sensors_receiving_per_hub[0] == 0U);
    CHECK(snapshot.sensors_receiving_per_hub[1] == 1U);

    bt_live_health_init(&health);
    sample.validity_flags = BT_SAMPLE_VALID_ACCELEROMETER;
    bt_live_health_note_sample(&health, &sample, 8U, 1U);
    CHECK(health.seen_mask == 0U);
    sample.validity_flags |= BT_SAMPLE_VALID_GYROSCOPE;
    sample.global_sensor_id = 12U;
    bt_live_health_note_sample(&health, &sample, 8U, 1U);
    CHECK(health.seen_mask == 0U);
    sample.global_sensor_id = 0U;
    sample.hub_id = 1U;
    bt_live_health_note_sample(&health, &sample, 8U, 1U);
    CHECK(health.seen_mask == 0U);
    publish(&health, 0U, 0U, 1U);
    CHECK(health.seen_mask == 0U);
}

static void test_sparse_selection_and_timer_wrap(void)
{
    bt_main_controller_t controller;
    bt_live_health_t health;
    bt_live_health_snapshot_t snapshot;
    fixture(&controller, &health, 0xFFFFFFF0U);
    controller.required_hub_mask = 0x05U;
    publish(&health, 0U, 7U, 0xFFFFFFF0U);
    publish(&health, 4U, 7U, 0xFFFFFFF0U);
    publish(&health, 8U, 7U, 0xFFFFFFF0U);
    bt_live_health_snapshot(&health, &controller, true, 0x20U, &snapshot);
    CHECK(snapshot.hubs_expected == 2U);
    CHECK(snapshot.sensors_expected == 6U);
    CHECK(snapshot.hubs_online == 2U);
    CHECK(snapshot.sensors_online == 5U);
    CHECK(snapshot.sensors_receiving == 2U);
    bt_live_health_snapshot(&health, &controller, true, 0x300U, &snapshot);
    CHECK(snapshot.sensors_receiving == 0U);
    CHECK(snapshot.hubs_online == 2U);
    bt_live_health_snapshot(&health, &controller, true, 0xA00U, &snapshot);
    CHECK(snapshot.hubs_online == 0U);
}

static void test_recovery_and_hub_reset(void)
{
    bt_main_controller_t controller;
    bt_live_health_t health;
    bt_live_health_snapshot_t snapshot;
    bt_can_event_t event = {0};
    fixture(&controller, &health, 1000U);
    event.event_code = BT_CAN_EVENT_SENSOR_RESET_ATTEMPTED;
    event.port_id = 0U; /* Hub 2 port 0/global 6 is offline in the fixture. */
    event.value = 1U;
    bt_live_health_note_event(&health, 2U, &event, 1000U);
    event.value = 2U;
    bt_live_health_note_event(&health, 2U, &event, 2500U);
    event.value = 3U;
    bt_live_health_note_event(&health, 2U, &event, 4000U);
    bt_live_health_note_event(&health, 2U, &event, 4500U);
    CHECK(health.sensors[6].retry_count == 3U);
    CHECK(health.sensors[6].last_reset_ms == 4000U);
    controller.hubs[2].last_heartbeat_ms = 5000U;
    bt_live_health_snapshot(&health, &controller, true, 5000U, &snapshot);
    CHECK(snapshot.sensor_state[6] == BT_LIVE_SENSOR_RECOVERING);
    CHECK(snapshot.sensor_reset_count[6] == 3U);
    controller.hubs[2].last_heartbeat_ms = 12000U;
    bt_live_health_snapshot(&health, &controller, true, 12000U, &snapshot);
    CHECK(snapshot.sensor_state[6] == BT_LIVE_SENSOR_CHECK);
    CHECK(snapshot.sensor_state[0] == BT_LIVE_SENSOR_HUB_OFF);
    controller.hubs[2].online_mask = 0x07U;
    bt_live_health_snapshot(&health, &controller, true, 12000U, &snapshot);
    CHECK(snapshot.sensor_state[6] == BT_LIVE_SENSOR_NO_DATA);
    publish(&health, 6U, 7U, 12000U);
    bt_live_health_snapshot(&health, &controller, true, 12000U, &snapshot);
    CHECK(snapshot.sensor_state[6] == BT_LIVE_SENSOR_LIVE);
    CHECK(!health.sensors[6].recovery_active);
    CHECK(health.sensors[6].retry_count == 0U);
    controller.session_id = 8U;
    publish(&health, 8U, 8U, 12001U);
    CHECK(health.sensors[6].reset_count == 3U); /* Session change retains diagnostics. */
    CHECK(health.sensors[6].reset_known);
    controller.state = BT_CONTROLLER_DISCOVERING;
    bt_live_health_snapshot(&health, &controller, true, 12001U, &snapshot);
    CHECK(snapshot.sensor_state[6] == BT_LIVE_SENSOR_READY);
    event.event_code = BT_CAN_EVENT_HUB_BOOT_RESET_CAUSE;
    event.port_id = BT_CAN_EVENT_HUB_PORT;
    bt_live_health_note_event(&health, 2U, &event, 12002U);
    CHECK(!health.sensors[6].reset_known);
    CHECK((health.seen_mask & (1U << 8U)) == 0U);
    CHECK(strcmp(bt_live_sensor_state_name(BT_LIVE_SENSOR_CHECK), "CHECK") == 0);
}

static void test_sensor_status_and_sample_rate(void)
{
    bt_main_controller_t controller;
    bt_live_health_t health;
    bt_live_health_snapshot_t snapshot;
    bt_can_sensor_status_t status = {0};
    bt_can_frame_t frame = {0};
    bt_can_event_t event = {0};
    unsigned index;
    fixture(&controller, &health, 1000U);
    status.flags = BT_CAN_SENSOR_INITIALIZING;
    status.reset_count_low = 12U;
    status.parser_error_low = 5U;
    CHECK(bt_can_pack_sensor_status(2U, 0U, &status, &frame) == BT_CAN_OK);
    bt_live_health_note_status(&health, &frame, 1000U);
    bt_live_health_snapshot(&health, &controller, true, 1001U, &snapshot);
    CHECK(snapshot.sensor_state[6] == BT_LIVE_SENSOR_RECOVERING);
    CHECK(snapshot.sensor_reset_count[6] == 12U);
    CHECK((snapshot.reset_low_only_mask & (1U << 6U)) != 0U);
    CHECK(snapshot.sensor_parser_error_low[6] == 5U);
    CHECK((snapshot.parser_known_mask & (1U << 6U)) != 0U);
    event.event_code = BT_CAN_EVENT_SENSOR_RESET_ATTEMPTED;
    event.port_id = 0U;
    event.value = 513U;
    bt_live_health_note_event(&health, 2U, &event, 1010U);
    bt_live_health_note_status(&health, &frame, 1020U);
    CHECK(health.sensors[6].reset_count == 513U);
    CHECK(!health.sensors[6].reset_low_only);

    for (index = 0U; index <= 100U; ++index) {
        publish(&health, 0U, 7U, 1000U + index * 10U);
    }
    bt_live_health_snapshot(&health, &controller, true, 2000U, &snapshot);
    CHECK(snapshot.sensor_rate[0] == 100U);
    CHECK((snapshot.rate_known_mask & 1U) != 0U);
    CHECK(snapshot.sensor_state[0] == BT_LIVE_SENSOR_LIVE);
    bt_live_health_snapshot(&health, &controller, true, 2501U, &snapshot);
    CHECK(snapshot.sensor_state[0] == BT_LIVE_SENSOR_NO_DATA);
    CHECK(snapshot.sensor_rate[0] == 0U);
    CHECK((snapshot.rate_known_mask & 1U) == 0U);
    controller.required_hub_mask = 0x05U;
    bt_live_health_snapshot(&health, &controller, false, 2501U, &snapshot);
    CHECK(snapshot.required_hub_mask == 0x05U);
    CHECK(snapshot.sensor_state[3] == BT_LIVE_SENSOR_UNUSED);
    CHECK(snapshot.sensor_state[6] == BT_LIVE_SENSOR_HUB_OFF);
}

static void test_network_connection_truth(void)
{
    bt_network_status_t status = {0};
    bt_network_status_validate(&status, 0U);
    CHECK(strcmp(bt_network_wifi_label(&status), "--") == 0);
    CHECK(strcmp(bt_network_server_label(&status), "--") == 0);
    status.valid = true;
    status.updated_ms = 1000U;
    bt_network_status_validate(&status, 1000U);
    CHECK(strcmp(bt_network_wifi_label(&status), "SETUP") == 0);
    CHECK(strcmp(bt_network_server_label(&status), "SETUP") == 0);
    status.wifi_configured = true;
    CHECK(strcmp(bt_network_wifi_label(&status), "WAIT") == 0);
    status.server_configured = true;
    CHECK(strcmp(bt_network_server_label(&status), "WAIT") == 0);
    status.wifi_connected = true;
    strcpy(status.ip_address, "192.168.0.10");
    bt_network_status_validate(&status, 1000U);
    CHECK(strcmp(bt_network_wifi_label(&status), "ON") == 0);
    CHECK(strcmp(bt_network_server_label(&status), "OFF") == 0);
    status.server_connected = true;
    bt_network_status_validate(&status, 4000U);
    CHECK(status.valid);
    CHECK(strcmp(bt_network_server_label(&status), "ON") == 0);
    bt_network_status_validate(&status, 4001U);
    CHECK(!status.valid);
    CHECK(!status.wifi_connected);
    CHECK(!status.server_connected);
    CHECK(status.ip_address[0] == '\0');
    CHECK(strcmp(bt_network_server_label(&status), "--") == 0);
    status.valid = true;
    status.updated_ms = 0xFFFFFFF0U;
    status.wifi_connected = true;
    status.server_connected = true;
    bt_network_status_validate(&status, 0x20U);
    CHECK(status.valid); /* Timer rollover must not discard a fresh snapshot. */
    CHECK(status.server_connected);
    status.wifi_connected = false;
    strcpy(status.ip_address, "192.168.0.10");
    bt_network_status_validate(&status, 0x20U);
    CHECK(!status.server_connected); /* A Wi-Fi drop invalidates backend status. */
    CHECK(status.ip_address[0] == '\0');
    status.wifi_connected = true;
    status.server_connected = true;
    status.wifi_configured = false;
    bt_network_status_validate(&status, 0x20U);
    CHECK(!status.wifi_connected);
    CHECK(!status.server_connected);
}

int main(void)
{
    test_counts_and_freshness();
    test_sessions_and_invalid_samples();
    test_sparse_selection_and_timer_wrap();
    test_recovery_and_hub_reset();
    test_sensor_status_and_sample_rate();
    test_network_connection_truth();
    printf("Live health: %u checks, %u failures.\n", checks, failures);
    return failures != 0U;
}
