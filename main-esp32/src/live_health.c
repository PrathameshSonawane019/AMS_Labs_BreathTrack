#include "live_health.h"

#include <string.h>

const char *bt_live_sensor_state_name(uint8_t state)
{
    switch (state) {
        case BT_LIVE_SENSOR_HUB_OFF: return "HUB OFF";
        case BT_LIVE_SENSOR_OFFLINE: return "OFFLINE";
        case BT_LIVE_SENSOR_RECOVERING: return "RECOVER";
        case BT_LIVE_SENSOR_CHECK: return "CHECK";
        case BT_LIVE_SENSOR_READY: return "READY";
        case BT_LIVE_SENSOR_NO_DATA: return "NO DATA";
        case BT_LIVE_SENSOR_LIVE: return "LIVE";
        default: return "--";
    }
}

static void begin_recovery(bt_live_sensor_diagnostics_t *sensor, uint32_t now_ms)
{
    if (!sensor->recovery_active) {
        sensor->recovery_active = true;
        sensor->recovery_started_ms = now_ms;
    }
}

void bt_live_health_note_event(bt_live_health_t *health, uint8_t hub_id,
                               const bt_can_event_t *event, uint32_t now_ms)
{
    bt_live_sensor_diagnostics_t *sensor;
    uint8_t index;
    if ((health == NULL) || (event == NULL) || (hub_id >= BT_CAN_HUB_COUNT)) {
        return;
    }
    if (event->event_code == BT_CAN_EVENT_HUB_BOOT_RESET_CAUSE) {
        for (index = 0U; index < BT_CAN_PORT_COUNT; ++index) {
            const uint8_t id = (uint8_t)(hub_id * BT_CAN_PORT_COUNT + index);
            memset(&health->sensors[id], 0, sizeof(health->sensors[id]));
            health->seen_mask &= (uint16_t)~(uint16_t)(1U << id);
            health->last_sample_ms[id] = 0U;
        }
        return;
    }
    if (event->port_id >= BT_CAN_PORT_COUNT) {
        return;
    }
    index = (uint8_t)(hub_id * BT_CAN_PORT_COUNT + event->port_id);
    sensor = &health->sensors[index];
    if (event->event_code == BT_CAN_EVENT_SENSOR_RESET_ATTEMPTED) {
        if (sensor->reset_event_seen && (sensor->reset_count == event->value)) {
            return; /* A duplicate event must not inflate the recovery streak. */
        }
        begin_recovery(sensor, now_ms);
        sensor->last_reset_ms = now_ms;
        sensor->reset_count = event->value;
        sensor->reset_known = true;
        sensor->reset_low_only = false;
        sensor->reset_event_seen = true;
        if (sensor->retry_count < UINT8_MAX) {
            ++sensor->retry_count;
        }
        health->seen_mask &= (uint16_t)~(uint16_t)(1U << index);
        sensor->window_started = false;
        sensor->rate_known = false;
    } else if (event->event_code == BT_CAN_EVENT_SENSOR_TIMEOUT) {
        begin_recovery(sensor, now_ms);
    } else if (event->event_code == BT_CAN_EVENT_SENSOR_RECOVERED) {
        sensor->recovery_active = false;
        sensor->retry_count = 0U;
    }
}

void bt_live_health_note_status(bt_live_health_t *health,
                                const bt_can_frame_t *frame, uint32_t now_ms)
{
    bt_can_route_t route = {0};
    bt_can_sensor_status_t status = {0};
    bt_live_sensor_diagnostics_t *sensor;
    if ((health == NULL) || (frame == NULL) ||
        (frame->id < BT_CAN_ID_SENSOR_BASE) ||
        ((frame->id & 0x07U) != BT_CAN_SENSOR_STATUS) ||
        (bt_can_unpack_sensor_status(frame, &route, &status) != BT_CAN_OK)) {
        return;
    }
    sensor = &health->sensors[route.hub_id * BT_CAN_PORT_COUNT + route.port_id];
    sensor->status_seen = true;
    sensor->last_status_ms = now_ms;
    sensor->status_flags = status.flags;
    sensor->parser_error_low = status.parser_error_low;
    if (!sensor->reset_event_seen) {
        sensor->reset_count = status.reset_count_low;
        sensor->reset_known = true;
        sensor->reset_low_only = true;
    }
}

void bt_live_health_init(bt_live_health_t *health)
{
    if (health != NULL) {
        memset(health, 0, sizeof(*health));
    }
}

void bt_live_health_note_sample(bt_live_health_t *health,
                                const bt_sensor_sample_t *sample,
                                uint32_t session_id, uint32_t now_ms)
{
    const uint32_t required = BT_SAMPLE_VALID_ACCELEROMETER |
                              BT_SAMPLE_VALID_GYROSCOPE;

    if ((health == NULL) || (sample == NULL) || (session_id == 0U) ||
        (sample->hub_id >= BT_CAN_HUB_COUNT) ||
        (sample->port_id >= BT_CAN_PORT_COUNT) ||
        (sample->global_sensor_id !=
         sample->hub_id * BT_CAN_PORT_COUNT + sample->port_id) ||
        ((sample->validity_flags & required) != required)) {
        return;
    }
    if (health->session_id != session_id) {
        uint8_t index;
        memset(health->last_sample_ms, 0, sizeof(health->last_sample_ms));
        health->seen_mask = 0U;
        for (index = 0U; index < BT_LIVE_SENSOR_COUNT; ++index) {
            health->sensors[index].window_started = false;
            health->sensors[index].rate_known = false;
        }
        health->session_id = session_id;
    }
    health->seen_mask |= (uint16_t)(1U << sample->global_sensor_id);
    health->last_sample_ms[sample->global_sensor_id] = now_ms;
    {
        bt_live_sensor_diagnostics_t *sensor = &health->sensors[sample->global_sensor_id];
        uint32_t elapsed;
        sensor->recovery_active = false;
        sensor->retry_count = 0U;
        if (!sensor->window_started) {
            sensor->window_started = true;
            sensor->rate_window_ms = now_ms;
            sensor->window_samples = 0U;
        }
        elapsed = (uint32_t)(now_ms - sensor->rate_window_ms);
        if (elapsed >= 1000U) {
            const uint32_t rate = (uint32_t)sensor->window_samples * 1000U / elapsed;
            sensor->sample_rate = (uint16_t)(rate > UINT16_MAX ? UINT16_MAX : rate);
            sensor->rate_known = true;
            sensor->rate_window_ms = now_ms;
            sensor->window_samples = 0U;
        }
        if (sensor->window_samples < UINT16_MAX) {
            ++sensor->window_samples;
        }
    }
}

void bt_live_health_snapshot(const bt_live_health_t *health,
                             const bt_main_controller_t *controller,
                             bool can_running, uint32_t now_ms,
                             bt_live_health_snapshot_t *snapshot)
{
    uint8_t hub_id;
    bool receiving;

    if (snapshot == NULL) {
        return;
    }
    memset(snapshot, 0, sizeof(*snapshot));
    if ((health == NULL) || (controller == NULL)) {
        return;
    }
    snapshot->controller_state = (uint8_t)controller->state;
    snapshot->commissioning = controller->commissioning_allow_unverified_configuration;
    snapshot->required_hub_mask = controller->required_hub_mask;
    receiving = can_running && (controller->state == BT_CONTROLLER_RECORDING) &&
                (controller->session_id != 0U) &&
                (health->session_id == controller->session_id);

    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        const uint8_t bit = (uint8_t)(1U << hub_id);
        const bt_controller_hub_status_t *hub = &controller->hubs[hub_id];
        uint8_t port_id;

        if ((controller->required_hub_mask & bit) == 0U) {
            continue;
        }
        ++snapshot->hubs_expected;
        snapshot->sensors_expected += BT_CAN_PORT_COUNT;
        for (port_id = 0U; port_id < BT_CAN_PORT_COUNT; ++port_id) {
            snapshot->sensor_state[hub_id * BT_CAN_PORT_COUNT + port_id] =
                BT_LIVE_SENSOR_HUB_OFF;
        }
        if (!can_running || ((controller->online_hub_mask & bit) == 0U) ||
            !hub->seen || ((uint32_t)(now_ms - hub->last_heartbeat_ms) >
                          BT_CONTROLLER_HEARTBEAT_TIMEOUT_MS)) {
            continue;
        }
        ++snapshot->hubs_online;
        snapshot->hubs_online_mask |= bit;
        for (port_id = 0U; port_id < BT_CAN_PORT_COUNT; ++port_id) {
            const uint8_t sensor_id =
                (uint8_t)(hub_id * BT_CAN_PORT_COUNT + port_id);
            const uint16_t sensor_bit = (uint16_t)(1U << sensor_id);
            const bt_live_sensor_diagnostics_t *diagnostic = &health->sensors[sensor_id];
            const bool reset_recent = diagnostic->reset_event_seen &&
                ((uint32_t)(now_ms - diagnostic->last_reset_ms) <= BT_LIVE_RECOVERY_NOTICE_MS);

            snapshot->sensor_reset_count[sensor_id] = diagnostic->reset_count;
            snapshot->sensor_parser_error_low[sensor_id] = diagnostic->parser_error_low;
            if (diagnostic->reset_known) { snapshot->reset_known_mask |= sensor_bit; }
            if (diagnostic->reset_low_only) { snapshot->reset_low_only_mask |= sensor_bit; }
            if (diagnostic->status_seen) { snapshot->parser_known_mask |= sensor_bit; }

            if ((hub->online_mask & (uint8_t)(1U << port_id)) == 0U) {
                if (diagnostic->recovery_active && (diagnostic->retry_count >= 3U) &&
                    ((uint32_t)(now_ms - diagnostic->recovery_started_ms) >= BT_LIVE_CHECK_AFTER_MS)) {
                    snapshot->sensor_state[sensor_id] = BT_LIVE_SENSOR_CHECK;
                } else if (reset_recent || (diagnostic->status_seen &&
                    ((uint32_t)(now_ms - diagnostic->last_status_ms) <= BT_LIVE_RECOVERY_NOTICE_MS) &&
                    ((diagnostic->status_flags & BT_CAN_SENSOR_INITIALIZING) != 0U))) {
                    snapshot->sensor_state[sensor_id] = BT_LIVE_SENSOR_RECOVERING;
                } else {
                    snapshot->sensor_state[sensor_id] = BT_LIVE_SENSOR_OFFLINE;
                }
                continue;
            }
            ++snapshot->sensors_online;
            ++snapshot->sensors_online_per_hub[hub_id];
            snapshot->sensor_state[sensor_id] =
                (controller->state == BT_CONTROLLER_RECORDING) ?
                BT_LIVE_SENSOR_NO_DATA : BT_LIVE_SENSOR_READY;
            if (receiving &&
                ((health->seen_mask & (uint16_t)(1U << sensor_id)) != 0U) &&
                ((uint32_t)(now_ms - health->last_sample_ms[sensor_id]) <=
                 BT_LIVE_SAMPLE_TIMEOUT_MS)) {
                ++snapshot->sensors_receiving;
                ++snapshot->sensors_receiving_per_hub[hub_id];
                snapshot->sensor_state[sensor_id] = BT_LIVE_SENSOR_LIVE;
                if (diagnostic->rate_known) {
                    snapshot->sensor_rate[sensor_id] = diagnostic->sample_rate;
                    snapshot->rate_known_mask |= sensor_bit;
                }
            }
        }
    }
}
