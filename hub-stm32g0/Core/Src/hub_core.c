#include "hub_core.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#define BT_HUB_CACHE_START 0U
#define BT_HUB_CACHE_STOP 1U
#define BT_HUB_CACHE_STATUS 2U
#define BT_HUB_CACHE_CONFIG 3U

static int32_t bt_u16_delta(uint16_t candidate, uint16_t reference)
{
    const uint16_t delta = (uint16_t)(candidate - reference);

    if (delta < 0x8000U) {
        return (int32_t)delta;
    }
    if (delta == 0x8000U) {
        return INT32_MIN;
    }
    return -(int32_t)((uint16_t)(reference - candidate));
}

static int64_t bt_u32_delta(uint32_t candidate, uint32_t reference)
{
    const uint32_t delta = candidate - reference;

    if (delta < 0x80000000UL) {
        return (int64_t)delta;
    }
    if (delta == 0x80000000UL) {
        return INT64_MIN;
    }
    return -(int64_t)(reference - candidate);
}

static uint16_t bt_read_u16(const uint8_t *bytes)
{
    return (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U));
}

static bool bt_enqueue_control(bt_hub_core_t *hub, const bt_can_frame_t *frame)
{
    bt_hub_control_queue_t *queue = &hub->control_tx;

    if (queue->count >= BT_HUB_CONTROL_QUEUE_CAPACITY) {
        ++hub->diagnostics.can_tx_control_drops;
        return false;
    }
    queue->frames[queue->tail] = *frame;
    queue->tail = (uint8_t)((queue->tail + 1U) % BT_HUB_CONTROL_QUEUE_CAPACITY);
    ++queue->count;
    return true;
}

static bool bt_enqueue_data(bt_hub_core_t *hub, const bt_can_frame_t *frame)
{
    bt_hub_data_queue_t *queue = &hub->data_tx;

    if (queue->count >= BT_HUB_DATA_QUEUE_CAPACITY) {
        ++hub->diagnostics.can_tx_data_drops;
        return false;
    }
    queue->frames[queue->tail] = *frame;
    queue->tail = (uint8_t)((queue->tail + 1U) % BT_HUB_DATA_QUEUE_CAPACITY);
    ++queue->count;
    return true;
}

static uint8_t bt_online_mask(const bt_hub_core_t *hub)
{
    uint8_t mask = 0U;
    uint8_t port_id;

    for (port_id = 0U; port_id < BT_CAN_PORT_COUNT; ++port_id) {
        if (hub->ports[port_id].online) {
            mask |= (uint8_t)(1U << port_id);
        }
    }
    return mask;
}

static uint8_t bt_port_accuracy(const bt_hub_port_status_t *port)
{
    uint8_t accuracy = port->accuracy[0];

    if (port->accuracy[1] < accuracy) {
        accuracy = port->accuracy[1];
    }
    if (port->accuracy[2] < accuracy) {
        accuracy = port->accuracy[2];
    }
    return port->online ? accuracy : 0U;
}

static bool bt_emit_heartbeat(bt_hub_core_t *hub)
{
    bt_can_heartbeat_t heartbeat = {0};
    bt_can_frame_t frame = {0};
    uint8_t packed_accuracy = 0U;

    if (bt_can_pack_accuracy(bt_port_accuracy(&hub->ports[0]),
                             bt_port_accuracy(&hub->ports[1]),
                             bt_port_accuracy(&hub->ports[2]),
                             &packed_accuracy) != BT_CAN_OK) {
        return false;
    }

    heartbeat.firmware_major = BT_HUB_FIRMWARE_MAJOR;
    heartbeat.firmware_minor = BT_HUB_FIRMWARE_MINOR;
    heartbeat.online_mask = bt_online_mask(hub);
    heartbeat.packed_accuracy = packed_accuracy;
    heartbeat.uart_error_low = (uint8_t)(
        hub->ports[0].uart_errors + hub->ports[0].parser_errors +
        hub->ports[1].uart_errors + hub->ports[1].parser_errors +
        hub->ports[2].uart_errors + hub->ports[2].parser_errors);
    heartbeat.can_drop_low = (uint8_t)(hub->diagnostics.can_tx_control_drops +
                                       hub->diagnostics.can_tx_data_drops);
    if (hub->synced) {
        heartbeat.flags |= BT_CAN_HEARTBEAT_SYNCED;
    }
    if ((hub->state == BT_HUB_STATE_RECORDING) ||
        (hub->state == BT_HUB_STATE_DRAINING)) {
        heartbeat.flags |= BT_CAN_HEARTBEAT_RECORDING;
    }
    if (hub->bus_off_history) {
        heartbeat.flags |= BT_CAN_HEARTBEAT_BUS_OFF_HISTORY;
    }
    if (hub->watchdog_reset_history) {
        heartbeat.flags |= BT_CAN_HEARTBEAT_WATCHDOG_RESET_HISTORY;
    }
    if (hub->configuration_valid) {
        heartbeat.flags |= BT_CAN_HEARTBEAT_CONFIG_VALID;
    }
    if (hub->error_passive) {
        heartbeat.flags |= BT_CAN_HEARTBEAT_ERROR_PASSIVE;
    }
    if (hub->saturation_history) {
        heartbeat.flags |= BT_CAN_HEARTBEAT_SATURATION_HISTORY;
    }
    if (hub->timing_degraded) {
        heartbeat.flags |= BT_CAN_HEARTBEAT_TIMING_DEGRADED;
    }

    if (bt_can_pack_heartbeat(hub->hub_id, &heartbeat, &frame) != BT_CAN_OK) {
        return false;
    }
    return bt_enqueue_control(hub, &frame);
}

static bool bt_emit_sensor_status(bt_hub_core_t *hub, uint8_t port_id)
{
    bt_hub_port_status_t *port;
    bt_can_sensor_status_t status = {0};
    bt_can_frame_t frame = {0};

    if (port_id >= BT_CAN_PORT_COUNT) {
        return false;
    }
    port = &hub->ports[port_id];
    status.sample_counter = hub->latest_counter;
    status.accel_accuracy = port->accuracy[0];
    status.gyro_accuracy = port->accuracy[1];
    status.mag_accuracy = port->accuracy[2];
    status.flags = port->latched_flags;
    if (port->online) {
        status.flags |= BT_CAN_SENSOR_ONLINE;
    }
    if (port->initializing) {
        status.flags |= BT_CAN_SENSOR_INITIALIZING;
    }
    if (port->stale) {
        status.flags |= BT_CAN_SENSOR_STALE;
    }
    status.reset_count_low = (uint8_t)port->reset_attempts;
    status.parser_error_low = (uint8_t)port->parser_errors;

    if (bt_can_pack_sensor_status(hub->hub_id, port_id, &status, &frame) != BT_CAN_OK) {
        return false;
    }
    if (!bt_enqueue_control(hub, &frame)) {
        return false;
    }

    /* Dynamic flags are reconstructed; all delivery-latched flags clear here. */
    port->latched_flags = 0U;
    return true;
}

static bool bt_emit_event(bt_hub_core_t *hub,
                          uint8_t code,
                          uint8_t port_id,
                          uint16_t value,
                          uint8_t severity,
                          uint8_t flags)
{
    bt_can_event_t event = {0};
    bt_can_frame_t frame = {0};

    event.event_code = code;
    event.port_id = port_id;
    event.sample_counter = hub->latest_counter;
    event.value = value;
    event.severity = severity;
    event.flags = flags;
    if (bt_can_pack_event(hub->hub_id, &event, &frame) != BT_CAN_OK) {
        return false;
    }
    return bt_enqueue_control(hub, &frame);
}

static bool bt_emit_anchor(bt_hub_core_t *hub,
                           uint16_t sync_sequence,
                           uint16_t sample_counter,
                           uint32_t local_time_us)
{
    bt_can_anchor_t anchor = {0};
    bt_can_frame_t frame = {0};

    anchor.sample_counter = sample_counter;
    anchor.local_time_us = local_time_us;
    anchor.sync_sequence = sync_sequence;
    if (bt_can_pack_anchor(hub->hub_id, &anchor, &frame) != BT_CAN_OK) {
        return false;
    }
    return bt_enqueue_control(hub, &frame);
}

static int8_t bt_cache_index(uint16_t identifier, uint8_t hub_id)
{
    if (identifier == BT_CAN_ID_START) {
        return (int8_t)BT_HUB_CACHE_START;
    }
    if (identifier == BT_CAN_ID_STOP) {
        return (int8_t)BT_HUB_CACHE_STOP;
    }
    if (identifier == BT_CAN_ID_STATUS_REQUEST) {
        return (int8_t)BT_HUB_CACHE_STATUS;
    }
    if (identifier == (uint16_t)(BT_CAN_ID_CONFIG_BASE + hub_id)) {
        return (int8_t)BT_HUB_CACHE_CONFIG;
    }
    return -1;
}

static uint8_t bt_command_kind(uint16_t identifier)
{
    if ((identifier >= BT_CAN_ID_CONFIG_BASE) &&
        (identifier < (BT_CAN_ID_CONFIG_BASE + BT_CAN_HUB_COUNT))) {
        return BT_CAN_ID_CONFIG_BASE;
    }
    return (uint8_t)identifier;
}

static bool bt_pack_ack(bt_hub_core_t *hub,
                        uint8_t command_kind,
                        uint8_t result,
                        uint16_t sequence,
                        uint32_t context,
                        bt_can_frame_t *frame)
{
    bt_can_ack_t ack = {0};

    ack.command_kind = command_kind;
    ack.result = result;
    ack.command_sequence = sequence;
    ack.context = context;
    return bt_can_pack_ack(hub->hub_id, &ack, frame) == BT_CAN_OK;
}

static void bt_cache_and_send_ack(bt_hub_core_t *hub,
                                  bt_hub_command_cache_t *cache,
                                  uint8_t command_kind,
                                  uint8_t result,
                                  uint16_t sequence,
                                  uint32_t context)
{
    cache->pending = false;
    if (bt_pack_ack(hub, command_kind, result, sequence, context, &cache->ack)) {
        (void)bt_enqueue_control(hub, &cache->ack);
    }
}

static void bt_send_uncached_conflict(bt_hub_core_t *hub,
                                      uint8_t command_kind,
                                      uint16_t sequence,
                                      uint32_t context)
{
    bt_can_frame_t frame = {0};

    if (bt_pack_ack(hub, command_kind, BT_CAN_ACK_CONFLICT,
                    sequence, context, &frame)) {
        (void)bt_enqueue_control(hub, &frame);
    }
    ++hub->diagnostics.command_conflicts;
}

static bool bt_prepare_command(bt_hub_core_t *hub,
                               const bt_can_frame_t *frame,
                               uint16_t sequence,
                               uint32_t conflict_context,
                               bt_hub_command_cache_t **cache_out)
{
    const int8_t index = bt_cache_index(frame->id, hub->hub_id);
    bt_hub_command_cache_t *cache;
    int32_t delta;

    if (index < 0) {
        return false;
    }
    cache = &hub->command_cache[(uint8_t)index];
    *cache_out = cache;
    if (!cache->valid) {
        cache->valid = true;
        cache->pending = false;
        cache->sequence = sequence;
        memcpy(cache->request, frame->data, BT_CAN_FRAME_LENGTH);
        return true;
    }

    delta = bt_u16_delta(sequence, cache->sequence);
    if (delta == 0) {
        if (memcmp(cache->request, frame->data, BT_CAN_FRAME_LENGTH) == 0) {
            ++hub->diagnostics.command_duplicates;
            if (!cache->pending) {
                (void)bt_enqueue_control(hub, &cache->ack);
            }
        } else {
            bt_send_uncached_conflict(hub, bt_command_kind(frame->id),
                                      sequence, conflict_context);
        }
        return false;
    }
    if ((delta == INT32_MIN) || (delta < 0)) {
        bt_send_uncached_conflict(hub, bt_command_kind(frame->id),
                                  sequence, conflict_context);
        return false;
    }

    cache->sequence = sequence;
    cache->pending = false;
    memcpy(cache->request, frame->data, BT_CAN_FRAME_LENGTH);
    return true;
}

static void bt_reset_session_streams(bt_hub_core_t *hub)
{
    uint8_t port_id;

    hub->latest_counter = 0U;
    hub->latest_counter_seen = false;
    for (port_id = 0U; port_id < BT_CAN_PORT_COUNT; ++port_id) {
        memset(hub->ports[port_id].stream_seen, 0,
               sizeof(hub->ports[port_id].stream_seen));
        memset(hub->ports[port_id].last_stream_counter, 0,
               sizeof(hub->ports[port_id].last_stream_counter));
    }
}

static bt_hub_result_t bt_process_sync(bt_hub_core_t *hub,
                                       const bt_can_frame_t *frame,
                                       uint32_t receive_local_us)
{
    bt_can_sync_t sync = {0};
    int32_t since_last = 1;

    if (bt_can_unpack_sync(frame, &sync) != BT_CAN_OK) {
        ++hub->diagnostics.sync_invalid;
        return BT_HUB_E_PROTOCOL;
    }
    ++hub->diagnostics.sync_received;

    if ((hub->state == BT_HUB_STATE_ARMED) &&
        (sync.flags == (BT_CAN_SYNC_TIME_VALID |
                        BT_CAN_SYNC_SESSION_ACTIVE |
                        BT_CAN_SYNC_DISCONTINUITY))) {
        hub->state = BT_HUB_STATE_RECORDING;
        hub->activation_sync_sequence = sync.sync_sequence;
        hub->sync_beacons_since_activation = 0U;
        hub->activation_main_time_ms = sync.main_time_ms;
        hub->activation_local_us = receive_local_us;
        hub->scheduler_anchor_beacon_index = 0U;
        hub->scheduler_anchor_local_us = receive_local_us;
        hub->last_sync_sequence = sync.sync_sequence;
        hub->last_sync_main_time_ms = sync.main_time_ms;
        hub->last_sync_local_us = receive_local_us;
        hub->sync_seen = true;
        hub->synced = true;
        hub->timing_degraded = false;
        bt_reset_session_streams(hub);
        (void)bt_emit_anchor(hub, sync.sync_sequence, 0U, receive_local_us);
        return BT_HUB_OK;
    }

    if (hub->sync_seen) {
        since_last = bt_u16_delta(sync.sync_sequence, hub->last_sync_sequence);
        if ((since_last == INT32_MIN) || (since_last <= 0)) {
            ++hub->diagnostics.sync_invalid;
            return BT_HUB_OK;
        }
        if (since_last > 1) {
            hub->diagnostics.sync_missed += (uint32_t)(since_last - 1);
        }
    }

    if ((hub->state == BT_HUB_STATE_RECORDING) ||
        (hub->state == BT_HUB_STATE_DRAINING)) {
        const uint32_t distance = hub->sync_beacons_since_activation +
                                  (uint32_t)since_last;
        const uint32_t expected_main = hub->activation_main_time_ms +
                                       distance * 100U;
        const uint32_t expected_local = hub->scheduler_anchor_local_us +
            (distance - hub->scheduler_anchor_beacon_index) * 100000UL;
        const int64_t phase_error = bt_u32_delta(receive_local_us, expected_local);
        const bool flags_ok =
            sync.flags == (BT_CAN_SYNC_TIME_VALID | BT_CAN_SYNC_SESSION_ACTIVE);

        hub->sync_beacons_since_activation = distance;
        if (!flags_ok || (sync.main_time_ms != expected_main) ||
            (phase_error == INT64_MIN)) {
            hub->synced = false;
            hub->timing_degraded = true;
            ++hub->diagnostics.sync_invalid;
        } else if ((phase_error > BT_HUB_SYNC_PHASE_LIMIT_US) ||
                   (phase_error < -BT_HUB_SYNC_PHASE_LIMIT_US)) {
            /* Rebase future edges without calling this observation trusted.
             * One subsequent in-tolerance beacon is required to re-enter sync. */
            hub->scheduler_anchor_beacon_index = distance;
            hub->scheduler_anchor_local_us = receive_local_us;
            hub->synced = false;
            hub->timing_degraded = true;
            ++hub->diagnostics.sync_invalid;
        } else {
            const uint16_t counter = (uint16_t)(distance * 10U);

            hub->scheduler_anchor_beacon_index = distance;
            hub->scheduler_anchor_local_us = receive_local_us;
            hub->synced = true;
            (void)bt_emit_anchor(hub, sync.sync_sequence, counter,
                                 receive_local_us);
        }
    }

    hub->last_sync_sequence = sync.sync_sequence;
    hub->last_sync_main_time_ms = sync.main_time_ms;
    hub->last_sync_local_us = receive_local_us;
    hub->sync_seen = true;
    return BT_HUB_OK;
}

static bt_hub_result_t bt_process_start(bt_hub_core_t *hub,
                                        const bt_can_frame_t *frame)
{
    bt_can_start_t start = {0};
    bt_hub_command_cache_t *cache = NULL;
    const uint16_t raw_sequence = bt_read_u16(&frame->data[4]);

    if (!bt_prepare_command(hub, frame, raw_sequence, hub->session_id, &cache)) {
        return BT_HUB_OK;
    }
    if ((frame->data[7] & (UINT8_MAX ^ BT_CAN_START_FLAGS_MASK)) != 0U) {
        bt_cache_and_send_ack(hub, cache, BT_CAN_ID_START, BT_CAN_ACK_INVALID,
                              raw_sequence, frame->data[7]);
        return BT_HUB_E_PROTOCOL;
    }
    if (frame->data[6] != BT_CAN_PROFILE_BASELINE) {
        bt_cache_and_send_ack(hub, cache, BT_CAN_ID_START,
                              BT_CAN_ACK_UNSUPPORTED, raw_sequence,
                              frame->data[6]);
        return BT_HUB_OK;
    }
    if (bt_can_unpack_start(frame, &start) != BT_CAN_OK) {
        bt_cache_and_send_ack(hub, cache, BT_CAN_ID_START, BT_CAN_ACK_INVALID,
                              raw_sequence, 0U);
        return BT_HUB_E_PROTOCOL;
    }
    if (hub->state != BT_HUB_STATE_IDLE) {
        bt_cache_and_send_ack(hub, cache, BT_CAN_ID_START, BT_CAN_ACK_BUSY,
                              start.command_sequence, hub->session_id);
        return BT_HUB_OK;
    }
    if (((start.flags & BT_CAN_START_ALLOW_DEGRADED) == 0U) &&
        (bt_online_mask(hub) != 0x07U)) {
        bt_cache_and_send_ack(hub, cache, BT_CAN_ID_START, BT_CAN_ACK_BUSY,
                              start.command_sequence, bt_online_mask(hub));
        return BT_HUB_OK;
    }

    hub->session_id = start.session_id;
    hub->state = BT_HUB_STATE_ARMED;
    hub->synced = false;
    bt_cache_and_send_ack(hub, cache, BT_CAN_ID_START, BT_CAN_ACK_OK,
                          start.command_sequence, start.session_id);
    return BT_HUB_OK;
}

static bt_hub_result_t bt_process_stop(bt_hub_core_t *hub,
                                       const bt_can_frame_t *frame)
{
    bt_can_stop_t stop = {0};
    bt_hub_command_cache_t *cache = NULL;
    const uint16_t raw_sequence = bt_read_u16(&frame->data[4]);

    if (!bt_prepare_command(hub, frame, raw_sequence, hub->session_id, &cache)) {
        return BT_HUB_OK;
    }
    if (bt_can_unpack_stop(frame, &stop) != BT_CAN_OK) {
        bt_cache_and_send_ack(hub, cache, BT_CAN_ID_STOP, BT_CAN_ACK_INVALID,
                              raw_sequence, 0U);
        return BT_HUB_E_PROTOCOL;
    }
    if (hub->state == BT_HUB_STATE_IDLE) {
        bt_cache_and_send_ack(hub, cache, BT_CAN_ID_STOP, BT_CAN_ACK_CONFLICT,
                              stop.command_sequence, 0U);
        return BT_HUB_OK;
    }
    if (stop.session_id != hub->session_id) {
        bt_cache_and_send_ack(hub, cache, BT_CAN_ID_STOP, BT_CAN_ACK_CONFLICT,
                              stop.command_sequence, hub->session_id);
        return BT_HUB_OK;
    }
    if (hub->state == BT_HUB_STATE_ARMED) {
        hub->state = BT_HUB_STATE_IDLE;
        hub->session_id = 0U;
        hub->synced = false;
        bt_cache_and_send_ack(hub, cache, BT_CAN_ID_STOP, BT_CAN_ACK_OK,
                              stop.command_sequence, stop.session_id);
        return BT_HUB_OK;
    }
    if (hub->state == BT_HUB_STATE_RECORDING) {
        bt_can_frame_t eventual_ack = {0};

        if (!bt_pack_ack(hub, BT_CAN_ID_STOP, BT_CAN_ACK_OK,
                         stop.command_sequence, stop.session_id,
                         &eventual_ack)) {
            bt_cache_and_send_ack(hub, cache, BT_CAN_ID_STOP,
                                  BT_CAN_ACK_INTERNAL_ERROR,
                                  stop.command_sequence, 1U);
            return BT_HUB_E_PROTOCOL;
        }
        hub->state = BT_HUB_STATE_DRAINING;
        cache->pending = true;
        hub->pending_stop_active = true;
        hub->pending_stop_sequence = stop.command_sequence;
        hub->pending_stop_ack = eventual_ack;
        return BT_HUB_OK;
    }

    bt_cache_and_send_ack(hub, cache, BT_CAN_ID_STOP, BT_CAN_ACK_BUSY,
                          stop.command_sequence, hub->session_id);
    return BT_HUB_OK;
}

static bt_hub_result_t bt_process_status_request(bt_hub_core_t *hub,
                                                 const bt_can_frame_t *frame)
{
    bt_can_status_request_t request = {0};
    bt_hub_command_cache_t *cache = NULL;
    const uint16_t raw_sequence = bt_read_u16(&frame->data[0]);
    uint8_t accepted = 0U;

    if (!bt_prepare_command(hub, frame, raw_sequence, 0U, &cache)) {
        return BT_HUB_OK;
    }
    if (bt_can_unpack_status_request(frame, &request) != BT_CAN_OK) {
        bt_cache_and_send_ack(hub, cache, BT_CAN_ID_STATUS_REQUEST,
                              BT_CAN_ACK_INVALID, raw_sequence, 0U);
        return BT_HUB_E_PROTOCOL;
    }
    if (((request.response_mask & BT_CAN_STATUS_SEND_HEARTBEAT) != 0U) &&
        (hub->control_tx.count <= (BT_HUB_CONTROL_QUEUE_CAPACITY - 2U)) &&
        bt_emit_heartbeat(hub)) {
        accepted |= BT_CAN_STATUS_SEND_HEARTBEAT;
    }
    if (((request.response_mask & BT_CAN_STATUS_SEND_SENSOR_STATUS) != 0U) &&
        (hub->control_tx.count <=
         (BT_HUB_CONTROL_QUEUE_CAPACITY - BT_CAN_PORT_COUNT - 1U))) {
        uint8_t port_id;

        for (port_id = 0U; port_id < BT_CAN_PORT_COUNT; ++port_id) {
            (void)bt_emit_sensor_status(hub, port_id);
        }
        accepted |= BT_CAN_STATUS_SEND_SENSOR_STATUS;
    }
    bt_cache_and_send_ack(hub, cache, BT_CAN_ID_STATUS_REQUEST, BT_CAN_ACK_OK,
                          request.command_sequence, accepted);
    return BT_HUB_OK;
}

static bt_hub_result_t bt_process_config(bt_hub_core_t *hub,
                                         const bt_can_frame_t *frame)
{
    bt_can_config_t config = {0};
    bt_hub_command_cache_t *cache = NULL;
    uint8_t decoded_hub = BT_CAN_NO_HUB;
    const uint16_t raw_sequence = bt_read_u16(&frame->data[2]);

    if (!bt_prepare_command(hub, frame, raw_sequence, frame->data[0], &cache)) {
        return BT_HUB_OK;
    }
    if ((bt_can_unpack_config(frame, &decoded_hub, &config) != BT_CAN_OK) ||
        (decoded_hub != hub->hub_id)) {
        bt_cache_and_send_ack(hub, cache, BT_CAN_ID_CONFIG_BASE,
                              BT_CAN_ACK_INVALID, raw_sequence, frame->data[0]);
        return BT_HUB_E_PROTOCOL;
    }
    bt_cache_and_send_ack(hub, cache, BT_CAN_ID_CONFIG_BASE,
                          BT_CAN_ACK_UNSUPPORTED, config.command_sequence,
                          config.opcode);
    return BT_HUB_OK;
}

void bt_hub_core_init(bt_hub_core_t *hub,
                      uint8_t hub_id,
                      uint32_t reset_flags_raw,
                      uint16_t reset_cause_compressed,
                      bool watchdog_reset,
                      bool configuration_valid,
                      uint32_t now_ms)
{
    uint8_t port_id;

    if (hub == NULL) {
        return;
    }
    memset(hub, 0, sizeof(*hub));
    hub->hub_id = (hub_id < BT_CAN_HUB_COUNT) ? hub_id : 0U;
    hub->state = BT_HUB_STATE_IDLE;
    hub->configuration_valid = configuration_valid && (hub_id < BT_CAN_HUB_COUNT);
    hub->watchdog_reset_history = watchdog_reset;
    hub->reset_flags_raw = reset_flags_raw;
    hub->reset_cause_compressed = reset_cause_compressed;
    hub->boot_event_pending = true;
    hub->next_heartbeat_ms = now_ms;
    for (port_id = 0U; port_id < BT_CAN_PORT_COUNT; ++port_id) {
        hub->ports[port_id].initializing = true;
    }
}

void bt_hub_core_tick(bt_hub_core_t *hub,
                      uint32_t now_ms,
                      uint32_t now_us,
                      bool transport_idle)
{
    (void)now_us;

    if (hub == NULL) {
        return;
    }
    if (hub->boot_event_pending) {
        if (bt_emit_event(hub, BT_CAN_EVENT_HUB_BOOT_RESET_CAUSE,
                          BT_CAN_EVENT_HUB_PORT, hub->reset_cause_compressed,
                          hub->watchdog_reset_history ? BT_CAN_SEVERITY_ERROR
                                                      : BT_CAN_SEVERITY_INFO,
                          BT_CAN_EVENT_STATE_ENTERED | BT_CAN_EVENT_LATCHED)) {
            hub->boot_event_pending = false;
            if (hub->watchdog_reset_history) {
                (void)bt_emit_event(hub, BT_CAN_EVENT_WATCHDOG_RESET_HISTORY,
                                    BT_CAN_EVENT_HUB_PORT, 1U,
                                    BT_CAN_SEVERITY_ERROR,
                                    BT_CAN_EVENT_STATE_ENTERED |
                                        BT_CAN_EVENT_LATCHED);
            }
            if (!hub->configuration_valid) {
                (void)bt_emit_event(hub, BT_CAN_EVENT_CONFIG_INVALID,
                                    BT_CAN_EVENT_HUB_PORT, 2U,
                                    BT_CAN_SEVERITY_ERROR,
                                    BT_CAN_EVENT_STATE_ENTERED |
                                        BT_CAN_EVENT_LATCHED);
            }
        }
    }

    if ((int32_t)(now_ms - hub->next_heartbeat_ms) >= 0) {
        if (bt_emit_heartbeat(hub)) {
            hub->next_heartbeat_ms = now_ms + BT_HUB_HEARTBEAT_PERIOD_MS;
        } else {
            hub->next_heartbeat_ms = now_ms + 100U;
        }
    }

    if ((hub->state == BT_HUB_STATE_DRAINING) &&
        (hub->data_tx.count == 0U) && transport_idle &&
        hub->pending_stop_active) {
        bt_hub_command_cache_t *cache =
            &hub->command_cache[BT_HUB_CACHE_STOP];

        if (bt_enqueue_control(hub, &hub->pending_stop_ack)) {
            if (cache->valid && cache->pending &&
                (cache->sequence == hub->pending_stop_sequence)) {
                cache->ack = hub->pending_stop_ack;
                cache->pending = false;
            }
            hub->state = BT_HUB_STATE_IDLE;
            hub->session_id = 0U;
            hub->synced = false;
            hub->pending_stop_active = false;
        }
    }
}

bt_hub_result_t bt_hub_core_ingest_can(bt_hub_core_t *hub,
                                        const bt_can_frame_t *frame,
                                        uint32_t receive_local_us,
                                        uint32_t now_ms)
{
    bt_can_route_t route = {0};

    (void)now_ms;
    if ((hub == NULL) || (frame == NULL)) {
        return BT_HUB_E_NULL;
    }
    ++hub->diagnostics.can_rx_frames;
    if ((frame->length != BT_CAN_FRAME_LENGTH) ||
        (bt_can_decode_id(frame->id, &route) != BT_CAN_OK)) {
        ++hub->diagnostics.can_rx_invalid;
        return BT_HUB_E_PROTOCOL;
    }

    switch (route.kind) {
        case BT_CAN_KIND_SYNC:
            return bt_process_sync(hub, frame, receive_local_us);
        case BT_CAN_KIND_START:
            return bt_process_start(hub, frame);
        case BT_CAN_KIND_STOP:
            return bt_process_stop(hub, frame);
        case BT_CAN_KIND_STATUS_REQUEST:
            return bt_process_status_request(hub, frame);
        case BT_CAN_KIND_CONFIG:
            if (route.hub_id == hub->hub_id) {
                return bt_process_config(hub, frame);
            }
            break;
        default:
            break;
    }
    ++hub->diagnostics.can_rx_unsupported;
    return BT_HUB_OK;
}

static int64_t bt_floor_div_10000(int64_t numerator)
{
    if (numerator >= 0) {
        return numerator / 10000;
    }
    return -(((-numerator) + 9999) / 10000);
}

bt_hub_result_t bt_hub_core_ingest_measurement(bt_hub_core_t *hub,
                                                uint8_t port_id,
                                                uint8_t sensor_type,
                                                int16_t x,
                                                int16_t y,
                                                int16_t z,
                                                uint8_t accuracy,
                                                uint32_t measurement_local_us,
                                                uint32_t now_ms,
                                                bool timing_estimated,
                                                bool saturated)
{
    bt_hub_port_status_t *port;
    bt_can_vector_t vector = {0};
    bt_can_frame_t frame = {0};
    uint32_t sync_slot;
    uint32_t scheduler_local;
    int64_t measurement_delta;
    int64_t slot_offset;
    int64_t extended_slot;
    uint16_t counter;
    int32_t stream_delta;

    if (hub == NULL) {
        return BT_HUB_E_NULL;
    }
    if ((port_id >= BT_CAN_PORT_COUNT) ||
        (sensor_type > BT_CAN_SENSOR_MAGNETOMETER) || (accuracy > 3U)) {
        return BT_HUB_E_RANGE;
    }
    port = &hub->ports[port_id];
    port->accuracy[sensor_type] = accuracy;
    port->last_report_ms[sensor_type] = now_ms;
    if (timing_estimated) {
        port->latched_flags |= BT_CAN_SENSOR_TIMING_ESTIMATED;
    }
    if (saturated) {
        port->latched_flags |= BT_CAN_SENSOR_SATURATED;
        hub->saturation_history = true;
        ++hub->diagnostics.saturation_count;
    }
    ++hub->diagnostics.sensor_reports;

    if (hub->state != BT_HUB_STATE_RECORDING) {
        ++hub->diagnostics.sensor_reports_outside_session;
        return BT_HUB_OK;
    }
    if (!hub->sync_seen) {
        return BT_HUB_E_PROTOCOL;
    }

    sync_slot = hub->sync_beacons_since_activation * 10U;
    scheduler_local = hub->scheduler_anchor_local_us +
        (hub->sync_beacons_since_activation -
         hub->scheduler_anchor_beacon_index) * 100000UL;
    measurement_delta = bt_u32_delta(measurement_local_us, scheduler_local);
    if (measurement_delta == INT64_MIN) {
        return BT_HUB_E_PROTOCOL;
    }
    /* Exact half-slot ties select the later slot. */
    slot_offset = bt_floor_div_10000(measurement_delta + 5000);
    extended_slot = (int64_t)sync_slot + slot_offset;
    if ((extended_slot < 0) || (extended_slot > UINT32_MAX)) {
        return BT_HUB_E_PROTOCOL;
    }
    counter = (uint16_t)((uint32_t)extended_slot);

    if (port->stream_seen[sensor_type]) {
        stream_delta = bt_u16_delta(counter,
                                    port->last_stream_counter[sensor_type]);
        if (stream_delta == 0) {
            ++hub->diagnostics.sensor_reports_duplicate;
            return BT_HUB_OK;
        }
        if ((stream_delta == INT32_MIN) || (stream_delta < 0)) {
            ++hub->diagnostics.sensor_reports_out_of_order;
            return BT_HUB_OK;
        }
    }
    port->stream_seen[sensor_type] = true;
    port->last_stream_counter[sensor_type] = counter;
    if (!hub->latest_counter_seen) {
        hub->latest_counter = counter;
        hub->latest_counter_seen = true;
    } else {
        const int32_t latest_delta = bt_u16_delta(counter,
                                                   hub->latest_counter);

        if ((latest_delta != INT32_MIN) && (latest_delta > 0)) {
            hub->latest_counter = counter;
        }
    }
    if (timing_estimated) {
        hub->timing_degraded = true;
    }

    vector.x = x;
    vector.y = y;
    vector.z = z;
    vector.sample_counter = counter;
    if (bt_can_pack_vector(hub->hub_id, port_id, sensor_type,
                           &vector, &frame) != BT_CAN_OK) {
        return BT_HUB_E_PROTOCOL;
    }
    if (!bt_enqueue_data(hub, &frame)) {
        return BT_HUB_E_QUEUE_FULL;
    }
    return BT_HUB_OK;
}

void bt_hub_core_update_port(bt_hub_core_t *hub,
                             uint8_t port_id,
                             bool online,
                             bool initializing,
                             bool stale,
                             const uint8_t accuracy[3],
                             uint32_t reset_attempts,
                             uint32_t parser_errors,
                             uint32_t uart_errors)
{
    bt_hub_port_status_t *port;

    if ((hub == NULL) || (port_id >= BT_CAN_PORT_COUNT) || (accuracy == NULL)) {
        return;
    }
    port = &hub->ports[port_id];
    port->online = online;
    port->initializing = initializing;
    port->stale = stale;
    memcpy(port->accuracy, accuracy, sizeof(port->accuracy));
    port->reset_attempts = reset_attempts;
    port->parser_errors = parser_errors;
    port->uart_errors = uart_errors;
    if (parser_errors != port->reported_parser_errors) {
        port->latched_flags |= BT_CAN_SENSOR_PARSER_ERROR;
        port->reported_parser_errors = parser_errors;
    }
    if (uart_errors != port->reported_uart_errors) {
        port->latched_flags |= BT_CAN_SENSOR_UART_ERROR;
        port->reported_uart_errors = uart_errors;
    }
    if (reset_attempts != port->reported_reset_attempts) {
        port->latched_flags |= BT_CAN_SENSOR_RESET_ATTEMPTED;
        port->reported_reset_attempts = reset_attempts;
    }
}

void bt_hub_core_note_sensor_event(bt_hub_core_t *hub,
                                   uint8_t event_code,
                                   uint8_t port_id,
                                   uint16_t value,
                                   uint8_t severity,
                                   uint8_t flags)
{
    if (hub == NULL) {
        return;
    }
    (void)bt_emit_event(hub, event_code, port_id, value, severity, flags);
}

void bt_hub_core_note_bus_off(bt_hub_core_t *hub, uint32_t now_ms)
{
    if (hub == NULL) {
        return;
    }
    hub->bus_off_history = true;
    hub->bus_off_started_ms = now_ms;
    ++hub->diagnostics.bus_off_count;
    (void)bt_emit_event(hub, BT_CAN_EVENT_CAN_BUS_OFF, BT_CAN_EVENT_HUB_PORT,
                        (uint16_t)hub->diagnostics.bus_off_count,
                        BT_CAN_SEVERITY_ERROR,
                        BT_CAN_EVENT_STATE_ENTERED | BT_CAN_EVENT_LATCHED |
                            BT_CAN_EVENT_DATA_LOSS);
}

void bt_hub_core_note_bus_recovered(bt_hub_core_t *hub, uint32_t now_ms)
{
    uint32_t duration;

    if (hub == NULL) {
        return;
    }
    duration = (now_ms - hub->bus_off_started_ms) / 10U;
    ++hub->diagnostics.bus_recovered_count;
    (void)bt_emit_event(hub, BT_CAN_EVENT_CAN_RECOVERED,
                        BT_CAN_EVENT_HUB_PORT,
                        (duration > UINT16_MAX) ? UINT16_MAX : (uint16_t)duration,
                        BT_CAN_SEVERITY_INFO, BT_CAN_EVENT_DATA_LOSS);
}

void bt_hub_core_set_error_passive(bt_hub_core_t *hub, bool error_passive)
{
    if (hub != NULL) {
        hub->error_passive = error_passive;
    }
}

void bt_hub_core_set_configuration_valid(bt_hub_core_t *hub,
                                         bool valid,
                                         uint16_t reason)
{
    if (hub == NULL) {
        return;
    }
    if (hub->configuration_valid && !valid) {
        (void)bt_emit_event(hub, BT_CAN_EVENT_CONFIG_INVALID,
                            BT_CAN_EVENT_HUB_PORT, reason,
                            BT_CAN_SEVERITY_ERROR,
                            BT_CAN_EVENT_STATE_ENTERED | BT_CAN_EVENT_LATCHED);
    }
    hub->configuration_valid = valid;
}

bool bt_hub_core_tx_peek(const bt_hub_core_t *hub, bt_can_frame_t *frame)
{
    if ((hub == NULL) || (frame == NULL)) {
        return false;
    }
    if (hub->control_tx.count != 0U) {
        *frame = hub->control_tx.frames[hub->control_tx.head];
        return true;
    }
    if (hub->data_tx.count != 0U) {
        *frame = hub->data_tx.frames[hub->data_tx.head];
        return true;
    }
    return false;
}

void bt_hub_core_tx_commit(bt_hub_core_t *hub)
{
    if (hub == NULL) {
        return;
    }
    if (hub->control_tx.count != 0U) {
        hub->control_tx.head = (uint8_t)((hub->control_tx.head + 1U) %
                                         BT_HUB_CONTROL_QUEUE_CAPACITY);
        --hub->control_tx.count;
    } else if (hub->data_tx.count != 0U) {
        hub->data_tx.head = (uint8_t)((hub->data_tx.head + 1U) %
                                      BT_HUB_DATA_QUEUE_CAPACITY);
        --hub->data_tx.count;
    }
}

uint16_t bt_hub_core_tx_pending(const bt_hub_core_t *hub)
{
    if (hub == NULL) {
        return 0U;
    }
    return (uint16_t)hub->control_tx.count + (uint16_t)hub->data_tx.count;
}
