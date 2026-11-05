#include "controller_core.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#define BT_BUCKET_ACCEL 0x01U
#define BT_BUCKET_GYRO 0x02U
#define BT_BUCKET_MAG 0x04U
#define BT_BUCKET_REQUIRED (BT_BUCKET_ACCEL | BT_BUCKET_GYRO)

static bool bt_time_reached(uint32_t now_ms, uint32_t deadline_ms)
{
    return (int32_t)(now_ms - deadline_ms) >= 0;
}

static uint8_t bt_popcount_u8(uint8_t value)
{
    uint8_t count = 0U;

    while (value != 0U) {
        count = (uint8_t)(count + (value & 1U));
        value >>= 1U;
    }
    return count;
}

static uint8_t bt_min_u8(uint8_t first, uint8_t second)
{
    return (first < second) ? first : second;
}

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

static uint8_t bt_expected_sensor_count(const bt_main_controller_t *controller)
{
    return (uint8_t)(bt_popcount_u8(controller->required_hub_mask) * BT_CAN_PORT_COUNT);
}

static void bt_reset_sensor_aggregation(bt_main_controller_t *controller,
                                        uint8_t hub_mask)
{
    uint8_t hub_id;

    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        uint8_t port_id;

        if ((hub_mask & (uint8_t)(1U << hub_id)) == 0U) {
            continue;
        }
        controller->hub_slot_seen[hub_id] = false;
        controller->hub_latest_slot[hub_id] = 0U;
        for (port_id = 0U; port_id < BT_CAN_PORT_COUNT; ++port_id) {
            const uint8_t sensor_index = (uint8_t)(hub_id * BT_CAN_PORT_COUNT + port_id);
            bt_controller_sensor_state_t *sensor = &controller->sensors[sensor_index];
            const bool status_seen = sensor->status_seen;
            const uint8_t accel_accuracy = sensor->accel_accuracy;
            const uint8_t gyro_accuracy = sensor->gyro_accuracy;
            const uint8_t mag_accuracy = sensor->mag_accuracy;
            const uint8_t status_flags = sensor->status_flags;

            memset(sensor, 0, sizeof(*sensor));
            sensor->status_seen = status_seen;
            sensor->accel_accuracy = accel_accuracy;
            sensor->gyro_accuracy = gyro_accuracy;
            sensor->mag_accuracy = mag_accuracy;
            sensor->status_flags = status_flags;
        }
    }
}

static bool bt_emit_frame(bt_main_controller_t *controller,
                          const bt_can_frame_t *frame)
{
    if ((controller->tx_callback == NULL) ||
        !controller->tx_callback(frame, controller->callback_context)) {
        ++controller->diagnostics.tx_failures;
        return false;
    }
    return true;
}

static void bt_refresh_presence(bt_main_controller_t *controller, uint32_t now_ms)
{
    uint8_t seen_mask = 0U;
    uint8_t online_mask = 0U;
    uint8_t configuration_valid_mask = 0U;
    uint8_t sensors_online = 0U;
    uint8_t hub_id;

    for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
        bt_controller_hub_status_t *hub = &controller->hubs[hub_id];
        const uint8_t bit = (uint8_t)(1U << hub_id);

        if (hub->seen) {
            seen_mask |= bit;
        }
        if (hub->seen &&
            ((uint32_t)(now_ms - hub->last_heartbeat_ms) <=
             BT_CONTROLLER_HEARTBEAT_TIMEOUT_MS)) {
            online_mask |= bit;
            if ((hub->heartbeat_flags & BT_CAN_HEARTBEAT_CONFIG_VALID) != 0U) {
                configuration_valid_mask |= bit;
            }
            if ((controller->required_hub_mask & bit) != 0U) {
                sensors_online = (uint8_t)(
                    sensors_online +
                    bt_popcount_u8((uint8_t)(hub->online_mask & 0x07U)));
            }
        }
    }

    controller->seen_hub_mask = seen_mask;
    controller->online_hub_mask = online_mask;
    controller->configuration_valid_hub_mask = configuration_valid_mask;
    controller->sensors_online = sensors_online;

    if ((controller->state == BT_CONTROLLER_DISCOVERING) ||
        (controller->state == BT_CONTROLLER_READY)) {
        const bool all_hubs =
            (online_mask & controller->required_hub_mask) == controller->required_hub_mask;
        const bool all_configurations_valid =
            (configuration_valid_mask & controller->required_hub_mask) ==
            controller->required_hub_mask;
        const bool all_sensors = sensors_online == bt_expected_sensor_count(controller);
        controller->state = (all_hubs && all_configurations_valid && all_sensors)
                                ? BT_CONTROLLER_READY
                                : BT_CONTROLLER_DISCOVERING;
    } else if ((online_mask & controller->required_hub_mask) !=
               controller->required_hub_mask) {
        controller->session_degraded = true;
    }
}

static void bt_reset_session(bt_main_controller_t *controller, uint32_t now_ms)
{
    controller->session_id = 0U;
    controller->activation_pending = false;
    controller->epoch_valid_hub_mask = 0U;
    controller->session_degraded = false;
    memset(&controller->command, 0, sizeof(controller->command));
    bt_reset_sensor_aggregation(controller, BT_CONTROLLER_ALL_HUBS_MASK);
    controller->state = BT_CONTROLLER_DISCOVERING;
    bt_refresh_presence(controller, now_ms);
}

static bool bt_send_sync(bt_main_controller_t *controller, uint32_t now_ms)
{
    bt_can_sync_t sync = {0};
    bt_can_frame_t frame = {0};
    const uint16_t candidate_sequence = (uint16_t)(controller->sync_sequence + 1U);
    const bool activate = controller->activation_pending;
    const bool active = activate || (controller->state == BT_CONTROLLER_RECORDING) ||
                        (controller->state == BT_CONTROLLER_STOPPING);

    sync.sync_sequence = candidate_sequence;
    sync.flags = BT_CAN_SYNC_TIME_VALID;

    if (activate) {
        sync.main_time_ms = now_ms;
        sync.flags |= BT_CAN_SYNC_SESSION_ACTIVE | BT_CAN_SYNC_DISCONTINUITY;
    } else if (active) {
        const uint16_t distance =
            (uint16_t)(candidate_sequence - controller->activation_sync_sequence);
        sync.main_time_ms = controller->activation_main_time_ms +
                            (uint32_t)distance * BT_CONTROLLER_SYNC_PERIOD_MS;
        sync.flags |= BT_CAN_SYNC_SESSION_ACTIVE;
    } else {
        sync.main_time_ms = now_ms;
    }

    if (bt_can_pack_sync(&sync, &frame) != BT_CAN_OK) {
        ++controller->diagnostics.invalid_frames;
        return false;
    }
    if (!bt_emit_frame(controller, &frame)) {
        controller->next_sync_due_ms = now_ms + BT_CONTROLLER_SYNC_PERIOD_MS;
        return false;
    }

    controller->sync_sequence = candidate_sequence;
    controller->next_sync_due_ms = now_ms + BT_CONTROLLER_SYNC_PERIOD_MS;
    ++controller->diagnostics.sync_frames_sent;

    if (activate) {
        uint8_t hub_id;

        controller->activation_pending = false;
        controller->activation_sync_sequence = candidate_sequence;
        controller->activation_main_time_ms = sync.main_time_ms;
        controller->activation_main_time_us = (uint64_t)sync.main_time_ms * 1000ULL;
        controller->epoch_valid_hub_mask = controller->required_hub_mask;
        for (hub_id = 0U; hub_id < BT_CAN_HUB_COUNT; ++hub_id) {
            if ((controller->required_hub_mask & (uint8_t)(1U << hub_id)) != 0U) {
                controller->hubs[hub_id].anchor_seen = false;
            }
        }
        bt_reset_sensor_aggregation(controller, controller->required_hub_mask);
        controller->state = BT_CONTROLLER_RECORDING;
    }
    return true;
}

static void bt_send_status_request(bt_main_controller_t *controller,
                                   uint32_t now_ms)
{
    bt_can_status_request_t request = {0};
    bt_can_frame_t frame = {0};
    const uint16_t candidate_sequence = (uint16_t)(controller->status_sequence + 1U);

    request.command_sequence = candidate_sequence;
    request.response_mask = BT_CAN_STATUS_SEND_HEARTBEAT |
                            BT_CAN_STATUS_SEND_SENSOR_STATUS;
    if (bt_can_pack_status_request(&request, &frame) != BT_CAN_OK) {
        ++controller->diagnostics.invalid_frames;
        return;
    }
    if (!bt_emit_frame(controller, &frame)) {
        controller->next_status_due_ms = now_ms +
            ((controller->state == BT_CONTROLLER_DISCOVERING)
                 ? BT_CONTROLLER_DISCOVERY_REQUEST_MS
                 : BT_CONTROLLER_STATUS_REQUEST_MS);
        return;
    }

    controller->status_sequence = candidate_sequence;
    controller->status_ack_mask = 0U;
    controller->next_status_due_ms = now_ms +
        ((controller->state == BT_CONTROLLER_DISCOVERING)
             ? BT_CONTROLLER_DISCOVERY_REQUEST_MS
             : BT_CONTROLLER_STATUS_REQUEST_MS);
    ++controller->diagnostics.status_requests_sent;
}

static void bt_prepare_command(bt_controller_command_t *command,
                               uint8_t kind,
                               uint16_t sequence,
                               uint8_t expected_mask,
                               const bt_can_frame_t *frame,
                               uint32_t now_ms)
{
    memset(command, 0, sizeof(*command));
    command->active = true;
    command->kind = kind;
    command->sequence = sequence;
    command->expected_mask = expected_mask;
    command->frame = *frame;
    command->last_send_ms = now_ms;
    command->deadline_ms = now_ms + BT_CONTROLLER_COMMAND_TIMEOUT_MS;
    command->last_failure_hub = BT_CAN_NO_HUB;
}

static bool bt_send_stop_command(bt_main_controller_t *controller,
                                 uint8_t expected_mask,
                                 uint32_t now_ms,
                                 bt_controller_state_t state)
{
    bt_can_stop_t stop = {0};
    bt_can_frame_t frame = {0};
    const uint16_t sequence = (uint16_t)(controller->stop_sequence + 1U);

    stop.session_id = controller->session_id;
    stop.command_sequence = sequence;
    stop.shutdown_policy = BT_CAN_STOP_DRAIN_BEFORE_ACK;
    if (bt_can_pack_stop(&stop, &frame) != BT_CAN_OK) {
        controller->state = BT_CONTROLLER_FAULT;
        return false;
    }

    controller->stop_sequence = sequence;
    bt_prepare_command(&controller->command, BT_CAN_ID_STOP, sequence,
                       expected_mask, &frame, now_ms);
    controller->state = state;
    if (!bt_emit_frame(controller, &frame)) {
        controller->command.last_send_ms = now_ms;
    }
    return true;
}

static void bt_cancel_partial_start(bt_main_controller_t *controller,
                                    uint32_t now_ms)
{
    /*
     * A missing Start ACK does not prove that the hub stayed idle: the Start
     * may have arrived while its ACK was lost.  Broadcast and confirm Stop at
     * every required hub, including hubs not known to be armed.
     */
    (void)bt_send_stop_command(controller, controller->required_hub_mask, now_ms,
                               BT_CONTROLLER_CANCELING_START);
}

static bool bt_update_stream_cursor(bt_main_controller_t *controller,
                                    bt_controller_stream_cursor_t *cursor,
                                    uint16_t counter,
                                    uint16_t expected_step)
{
    int32_t delta;

    if (!cursor->seen) {
        cursor->seen = true;
        cursor->counter = counter;
        return true;
    }

    delta = bt_u16_delta(counter, cursor->counter);
    if (delta == 0) {
        ++controller->diagnostics.vector_duplicates;
        return false;
    }
    if ((delta == INT32_MIN) || (delta < 0)) {
        ++controller->diagnostics.vector_out_of_order;
        return false;
    }
    if ((uint32_t)delta > expected_step) {
        controller->diagnostics.vector_missing_reports +=
            (uint32_t)(delta - 1) / expected_step;
    }
    cursor->counter = counter;
    return true;
}

static bool bt_extend_slot(bt_main_controller_t *controller,
                           uint8_t hub_id,
                           uint16_t counter,
                           uint64_t *extended_slot)
{
    if (!controller->hub_slot_seen[hub_id]) {
        if (counter >= 0x8000U) {
            return false;
        }
        controller->hub_slot_seen[hub_id] = true;
        controller->hub_latest_slot[hub_id] = counter;
        *extended_slot = counter;
        return true;
    }

    {
        const uint64_t latest = controller->hub_latest_slot[hub_id];
        const int32_t delta = bt_u16_delta(counter, (uint16_t)latest);

        if (delta == INT32_MIN) {
            return false;
        }
        if ((delta < 0) && ((uint64_t)(-delta) > latest)) {
            return false;
        }
        *extended_slot = (delta >= 0)
                             ? latest + (uint32_t)delta
                             : latest - (uint32_t)(-delta);
        if (*extended_slot > latest) {
            controller->hub_latest_slot[hub_id] = *extended_slot;
        }
    }
    return true;
}

static bt_controller_sample_bucket_t *bt_find_bucket(
    bt_controller_sensor_state_t *sensor,
    uint64_t extended_slot)
{
    uint8_t index;

    for (index = 0U; index < BT_CONTROLLER_BUCKETS_PER_SENSOR; ++index) {
        bt_controller_sample_bucket_t *bucket = &sensor->buckets[index];
        if (bucket->used && (bucket->extended_slot == extended_slot)) {
            return bucket;
        }
    }
    return NULL;
}

static bt_controller_sample_bucket_t *bt_find_unused_bucket(
    bt_controller_sensor_state_t *sensor)
{
    uint8_t index;

    for (index = 0U; index < BT_CONTROLLER_BUCKETS_PER_SENSOR; ++index) {
        if (!sensor->buckets[index].used) {
            return &sensor->buckets[index];
        }
    }
    return NULL;
}

static bt_controller_sample_bucket_t *bt_find_oldest_bucket(
    bt_controller_sensor_state_t *sensor)
{
    bt_controller_sample_bucket_t *oldest = NULL;
    uint8_t index;

    for (index = 0U; index < BT_CONTROLLER_BUCKETS_PER_SENSOR; ++index) {
        bt_controller_sample_bucket_t *bucket = &sensor->buckets[index];
        if (bucket->used &&
            ((oldest == NULL) || (bucket->extended_slot < oldest->extended_slot))) {
            oldest = bucket;
        }
    }
    return oldest;
}

static void bt_emit_bucket(bt_main_controller_t *controller,
                           uint8_t sensor_index,
                           bt_controller_sample_bucket_t *bucket)
{
    bt_controller_sensor_state_t *sensor = &controller->sensors[sensor_index];
    const uint8_t hub_id = (uint8_t)(sensor_index / BT_CAN_PORT_COUNT);
    const uint8_t port_id = (uint8_t)(sensor_index % BT_CAN_PORT_COUNT);

    if ((bucket->have_mask & BT_BUCKET_REQUIRED) == BT_BUCKET_REQUIRED) {
        bt_sensor_sample_t sample;
        uint8_t accuracy;
        uint8_t axis;

        memset(&sample, 0, sizeof(sample));
        sample.global_sensor_id = sensor_index;
        sample.hub_id = hub_id;
        sample.port_id = port_id;
        sample.sample_counter = bucket->counter;
        sample.timestamp_us = controller->activation_main_time_us +
                              bucket->extended_slot * 10000ULL;
        sample.validity_flags = BT_SAMPLE_VALID_ACCELEROMETER |
                                BT_SAMPLE_VALID_GYROSCOPE;
        accuracy = bt_min_u8(sensor->accel_accuracy, sensor->gyro_accuracy);

        for (axis = 0U; axis < 3U; ++axis) {
            sample.accel_mg[axis] = bucket->accel[axis];
            sample.gyro_cdeg_s[axis] = bucket->gyro[axis];
        }
        if ((bucket->have_mask & BT_BUCKET_MAG) != 0U) {
            for (axis = 0U; axis < 3U; ++axis) {
                sample.mag_dut[axis] = bucket->mag[axis];
            }
            sample.validity_flags |= BT_SAMPLE_VALID_MAGNETOMETER;
            accuracy = bt_min_u8(accuracy, sensor->mag_accuracy);
        }
        sample.accuracy = accuracy;

        if ((sensor->status_flags & BT_CAN_SENSOR_TIMING_ESTIMATED) != 0U) {
            sample.validity_flags |= BT_SAMPLE_TIMING_ESTIMATED;
        }
        if ((sensor->status_flags & BT_CAN_SENSOR_ONLINE) != 0U) {
            sample.validity_flags |= BT_SAMPLE_SENSOR_ONLINE;
        }
        if ((sensor->status_flags & BT_CAN_SENSOR_SATURATED) != 0U) {
            sample.validity_flags |= BT_SAMPLE_SATURATED;
        }
        if ((controller->hubs[hub_id].heartbeat_flags & BT_CAN_HEARTBEAT_SYNCED) != 0U) {
            sample.validity_flags |= BT_SAMPLE_HUB_SYNCED;
        }
        if (sensor->emitted_seen &&
            ((uint16_t)(bucket->counter - sensor->last_emitted_counter) != 1U)) {
            sample.validity_flags |= BT_SAMPLE_GAP_BEFORE;
        }

        sensor->emitted_seen = true;
        sensor->last_emitted_counter = bucket->counter;
        if (controller->sample_callback != NULL) {
            controller->sample_callback(&sample, controller->callback_context);
            ++controller->diagnostics.samples_emitted;
        } else {
            ++controller->diagnostics.aggregate_dropped;
        }
    } else {
        ++controller->diagnostics.aggregate_incomplete;
    }

    memset(bucket, 0, sizeof(*bucket));
}

static void bt_flush_sensor(bt_main_controller_t *controller,
                            uint8_t sensor_index,
                            uint32_t now_ms,
                            bool force)
{
    bt_controller_sensor_state_t *sensor = &controller->sensors[sensor_index];
    const uint8_t hub_id = (uint8_t)(sensor_index / BT_CAN_PORT_COUNT);

    for (;;) {
        bt_controller_sample_bucket_t *candidate = NULL;
        uint8_t index;

        for (index = 0U; index < BT_CONTROLLER_BUCKETS_PER_SENSOR; ++index) {
            bt_controller_sample_bucket_t *bucket = &sensor->buckets[index];
            bool eligible;

            if (!bucket->used) {
                continue;
            }
            eligible = force ||
                       ((controller->hub_latest_slot[hub_id] > bucket->extended_slot + 1ULL) ||
                        ((uint32_t)(now_ms - bucket->first_seen_ms) >=
                         BT_CONTROLLER_AGGREGATE_FLUSH_MS));
            if (eligible &&
                ((candidate == NULL) ||
                 (bucket->extended_slot < candidate->extended_slot))) {
                candidate = bucket;
            }
        }
        if (candidate == NULL) {
            return;
        }
        bt_emit_bucket(controller, sensor_index, candidate);
    }
}

static void bt_flush_all_samples(bt_main_controller_t *controller,
                                 uint32_t now_ms,
                                 bool force)
{
    uint8_t sensor_index;

    for (sensor_index = 0U;
         sensor_index < (BT_CAN_HUB_COUNT * BT_CAN_PORT_COUNT);
         ++sensor_index) {
        bt_flush_sensor(controller, sensor_index, now_ms, force);
    }
}

static bt_controller_result_t bt_process_vector(bt_main_controller_t *controller,
                                                const bt_can_frame_t *frame,
                                                uint32_t now_ms)
{
    bt_can_route_t route = {0};
    bt_can_vector_t vector = {0};
    bt_controller_sensor_state_t *sensor;
    bt_controller_sample_bucket_t *bucket;
    uint64_t extended_slot;
    uint8_t sensor_index;
    uint8_t stream_index;
    uint8_t have_bit;
    uint16_t expected_step;

    if (bt_can_unpack_vector(frame, &route, &vector) != BT_CAN_OK) {
        return BT_CONTROLLER_E_PROTOCOL;
    }
    if (controller->state != BT_CONTROLLER_RECORDING &&
        controller->state != BT_CONTROLLER_STOPPING) {
        ++controller->diagnostics.frames_outside_session;
        return BT_CONTROLLER_OK;
    }
    if ((controller->epoch_valid_hub_mask & (uint8_t)(1U << route.hub_id)) == 0U) {
        ++controller->diagnostics.frames_wrong_epoch;
        return BT_CONTROLLER_OK;
    }

    sensor_index = (uint8_t)(route.hub_id * BT_CAN_PORT_COUNT + route.port_id);
    sensor = &controller->sensors[sensor_index];
    stream_index = route.sensor_type;
    expected_step = (route.sensor_type == BT_CAN_SENSOR_MAGNETOMETER) ? 2U : 1U;
    if (!bt_update_stream_cursor(controller, &sensor->streams[stream_index],
                                 vector.sample_counter, expected_step)) {
        return BT_CONTROLLER_OK;
    }
    if (!bt_extend_slot(controller, route.hub_id, vector.sample_counter,
                        &extended_slot)) {
        ++controller->diagnostics.frames_wrong_epoch;
        return BT_CONTROLLER_OK;
    }

    bucket = bt_find_bucket(sensor, extended_slot);
    if (bucket == NULL) {
        bucket = bt_find_unused_bucket(sensor);
    }
    if (bucket == NULL) {
        bucket = bt_find_oldest_bucket(sensor);
        if (bucket != NULL) {
            bt_emit_bucket(controller, sensor_index, bucket);
        }
    }
    if (bucket == NULL) {
        ++controller->diagnostics.aggregate_dropped;
        return BT_CONTROLLER_OK;
    }

    if (!bucket->used) {
        memset(bucket, 0, sizeof(*bucket));
        bucket->used = true;
        bucket->counter = vector.sample_counter;
        bucket->extended_slot = extended_slot;
        bucket->first_seen_ms = now_ms;
    }

    if (route.sensor_type == BT_CAN_SENSOR_ACCELEROMETER) {
        have_bit = BT_BUCKET_ACCEL;
        bucket->accel[0] = vector.x;
        bucket->accel[1] = vector.y;
        bucket->accel[2] = vector.z;
    } else if (route.sensor_type == BT_CAN_SENSOR_GYROSCOPE) {
        have_bit = BT_BUCKET_GYRO;
        bucket->gyro[0] = vector.x;
        bucket->gyro[1] = vector.y;
        bucket->gyro[2] = vector.z;
    } else {
        have_bit = BT_BUCKET_MAG;
        bucket->mag[0] = vector.x;
        bucket->mag[1] = vector.y;
        bucket->mag[2] = vector.z;
    }
    bucket->have_mask |= have_bit;
    bt_flush_sensor(controller, sensor_index, now_ms, false);
    return BT_CONTROLLER_OK;
}

static bt_controller_result_t bt_process_sensor_status(
    bt_main_controller_t *controller,
    const bt_can_frame_t *frame)
{
    bt_can_route_t route = {0};
    bt_can_sensor_status_t status = {0};
    bt_controller_sensor_state_t *sensor;
    uint8_t sensor_index;

    if (bt_can_unpack_sensor_status(frame, &route, &status) != BT_CAN_OK) {
        return BT_CONTROLLER_E_PROTOCOL;
    }
    sensor_index = (uint8_t)(route.hub_id * BT_CAN_PORT_COUNT + route.port_id);
    sensor = &controller->sensors[sensor_index];
    sensor->status_seen = true;
    sensor->accel_accuracy = status.accel_accuracy;
    sensor->gyro_accuracy = status.gyro_accuracy;
    sensor->mag_accuracy = status.mag_accuracy;
    sensor->status_flags = status.flags;
    if ((status.flags & BT_CAN_SENSOR_TIMING_ESTIMATED) != 0U) {
        controller->session_degraded = true;
    }
    return BT_CONTROLLER_OK;
}

static bt_controller_result_t bt_process_heartbeat(bt_main_controller_t *controller,
                                                   const bt_can_frame_t *frame,
                                                   uint32_t now_ms)
{
    bt_can_heartbeat_t heartbeat = {0};
    bt_controller_hub_status_t *hub;
    uint8_t hub_id;
    uint8_t accuracy[BT_CAN_PORT_COUNT] = {0};
    uint8_t port_id;

    if (bt_can_unpack_heartbeat(frame, &hub_id, &heartbeat) != BT_CAN_OK) {
        return BT_CONTROLLER_E_PROTOCOL;
    }
    if (bt_can_unpack_accuracy(heartbeat.packed_accuracy,
                               &accuracy[0], &accuracy[1], &accuracy[2]) != BT_CAN_OK) {
        return BT_CONTROLLER_E_PROTOCOL;
    }

    hub = &controller->hubs[hub_id];
    hub->seen = true;
    hub->last_heartbeat_ms = now_ms;
    hub->firmware_major = heartbeat.firmware_major;
    hub->firmware_minor = heartbeat.firmware_minor;
    hub->online_mask = heartbeat.online_mask;
    hub->heartbeat_flags = heartbeat.flags;
    hub->uart_error_low = heartbeat.uart_error_low;
    hub->can_drop_low = heartbeat.can_drop_low;
    for (port_id = 0U; port_id < BT_CAN_PORT_COUNT; ++port_id) {
        const uint8_t sensor_index = (uint8_t)(hub_id * BT_CAN_PORT_COUNT + port_id);
        bt_controller_sensor_state_t *sensor = &controller->sensors[sensor_index];

        hub->heartbeat_accuracy[port_id] = accuracy[port_id];
        sensor->accel_accuracy = accuracy[port_id];
        sensor->gyro_accuracy = accuracy[port_id];
        sensor->mag_accuracy = accuracy[port_id];
        sensor->status_flags = (uint8_t)(sensor->status_flags & 0xFEU);
        if ((heartbeat.online_mask & (uint8_t)(1U << port_id)) != 0U) {
            sensor->status_flags |= BT_CAN_SENSOR_ONLINE;
        }
    }
    if ((heartbeat.flags & BT_CAN_HEARTBEAT_TIMING_DEGRADED) != 0U) {
        controller->session_degraded = true;
    }
    bt_refresh_presence(controller, now_ms);
    return BT_CONTROLLER_OK;
}

static bt_controller_result_t bt_process_anchor(bt_main_controller_t *controller,
                                                const bt_can_frame_t *frame)
{
    bt_can_anchor_t anchor = {0};
    bt_controller_hub_status_t *hub;
    uint8_t hub_id;
    uint16_t sequence_distance;
    uint16_t expected_counter;
    uint64_t extended_local;
    uint64_t main_time_us;
    int64_t offset;

    if (bt_can_unpack_anchor(frame, &hub_id, &anchor) != BT_CAN_OK) {
        return BT_CONTROLLER_E_PROTOCOL;
    }
    if ((controller->state != BT_CONTROLLER_RECORDING &&
         controller->state != BT_CONTROLLER_STOPPING) ||
        ((controller->epoch_valid_hub_mask & (uint8_t)(1U << hub_id)) == 0U)) {
        ++controller->diagnostics.anchor_invalid;
        return BT_CONTROLLER_OK;
    }

    sequence_distance =
        (uint16_t)(anchor.sync_sequence - controller->activation_sync_sequence);
    if ((sequence_distance >= 0x8000U) ||
        (bt_u16_delta(anchor.sync_sequence, controller->sync_sequence) > 0)) {
        ++controller->diagnostics.anchor_invalid;
        controller->session_degraded = true;
        return BT_CONTROLLER_OK;
    }
    expected_counter = (uint16_t)((uint32_t)sequence_distance * 10U);
    if (anchor.sample_counter != expected_counter) {
        ++controller->diagnostics.anchor_invalid;
        controller->session_degraded = true;
        return BT_CONTROLLER_OK;
    }

    hub = &controller->hubs[hub_id];
    if (!hub->anchor_seen) {
        extended_local = anchor.local_time_us;
    } else {
        const int64_t local_delta =
            bt_u32_delta(anchor.local_time_us, (uint32_t)hub->last_anchor_local_us);
        if ((local_delta == INT64_MIN) || (local_delta <= 0)) {
            ++controller->diagnostics.anchor_invalid;
            controller->session_degraded = true;
            return BT_CONTROLLER_OK;
        }
        extended_local = hub->last_anchor_local_us + (uint64_t)local_delta;
    }

    main_time_us = controller->activation_main_time_us +
                   (uint64_t)sequence_distance * 100000ULL;
    offset = (int64_t)main_time_us - (int64_t)extended_local;
    if (hub->anchor_seen) {
        int64_t residual = offset - hub->anchor_offset_us;
        uint64_t magnitude;

        if (residual > INT32_MAX) {
            residual = INT32_MAX;
        } else if (residual < INT32_MIN) {
            residual = INT32_MIN;
        }
        hub->last_anchor_residual_us = (int32_t)residual;
        magnitude = (residual < 0) ? (uint64_t)(-residual) : (uint64_t)residual;
        if (magnitude > hub->max_anchor_residual_us) {
            hub->max_anchor_residual_us =
                (magnitude > UINT32_MAX) ? UINT32_MAX : (uint32_t)magnitude;
        }
    }
    hub->anchor_seen = true;
    hub->last_anchor_counter = anchor.sample_counter;
    hub->last_anchor_sync_sequence = anchor.sync_sequence;
    hub->last_anchor_local_us = extended_local;
    hub->anchor_offset_us = offset;
    ++controller->diagnostics.anchor_valid;
    return BT_CONTROLLER_OK;
}

static bt_controller_result_t bt_process_event(bt_main_controller_t *controller,
                                               const bt_can_frame_t *frame,
                                               uint32_t now_ms)
{
    bt_can_event_t event = {0};
    uint8_t hub_id;

    if (bt_can_unpack_event(frame, &hub_id, &event) != BT_CAN_OK) {
        return BT_CONTROLLER_E_PROTOCOL;
    }
    if (event.event_code == BT_CAN_EVENT_HUB_BOOT_RESET_CAUSE) {
        uint8_t port_id;

        ++controller->hubs[hub_id].boot_events;
        controller->hubs[hub_id].anchor_seen = false;
        controller->hubs[hub_id].online_mask = 0U;
        controller->hubs[hub_id].heartbeat_flags = 0U;
        controller->hubs[hub_id].last_heartbeat_ms =
            now_ms - BT_CONTROLLER_HEARTBEAT_TIMEOUT_MS - 1U;
        if ((controller->state == BT_CONTROLLER_RECORDING) ||
            (controller->state == BT_CONTROLLER_STOPPING)) {
            controller->epoch_valid_hub_mask &= (uint8_t)~(1U << hub_id);
            controller->session_degraded = true;
            ++controller->diagnostics.hub_boots_during_session;
            bt_reset_sensor_aggregation(controller, (uint8_t)(1U << hub_id));
        }
        for (port_id = 0U; port_id < BT_CAN_PORT_COUNT; ++port_id) {
            bt_controller_sensor_state_t *sensor =
                &controller->sensors[hub_id * BT_CAN_PORT_COUNT + port_id];
            sensor->status_seen = false;
            sensor->accel_accuracy = 0U;
            sensor->gyro_accuracy = 0U;
            sensor->mag_accuracy = 0U;
            sensor->status_flags = 0U;
        }
    }
    if ((event.event_code == BT_CAN_EVENT_CAN_BUS_OFF) ||
        ((event.flags & BT_CAN_EVENT_DATA_LOSS) != 0U)) {
        controller->session_degraded = true;
    }
    if (controller->event_callback != NULL) {
        controller->event_callback(hub_id, &event, controller->callback_context);
    }
    bt_refresh_presence(controller, now_ms);
    return BT_CONTROLLER_OK;
}

static bt_controller_result_t bt_process_ack(bt_main_controller_t *controller,
                                             const bt_can_frame_t *frame,
                                             uint32_t now_ms)
{
    bt_can_ack_t ack = {0};
    bt_controller_command_t *command = &controller->command;
    uint8_t hub_id;
    uint8_t hub_bit;

    if (bt_can_unpack_ack(frame, &hub_id, &ack) != BT_CAN_OK) {
        return BT_CONTROLLER_E_PROTOCOL;
    }
    hub_bit = (uint8_t)(1U << hub_id);
    if (ack.command_kind == BT_CAN_ID_STATUS_REQUEST) {
        if (ack.command_sequence != controller->status_sequence) {
            ++controller->diagnostics.ack_unexpected;
        } else if ((controller->status_ack_mask & hub_bit) != 0U) {
            ++controller->diagnostics.ack_duplicates;
        } else {
            controller->status_ack_mask |= hub_bit;
            if ((ack.result == BT_CAN_ACK_OK) &&
                (ack.context == (BT_CAN_STATUS_SEND_HEARTBEAT |
                                 BT_CAN_STATUS_SEND_SENSOR_STATUS))) {
                ++controller->diagnostics.status_acks;
            } else {
                ++controller->diagnostics.status_ack_failures;
            }
        }
        return BT_CONTROLLER_OK;
    }
    if (!command->active || (ack.command_kind != command->kind) ||
        (ack.command_sequence != command->sequence) ||
        ((command->expected_mask & hub_bit) == 0U)) {
        ++controller->diagnostics.ack_unexpected;
        return BT_CONTROLLER_OK;
    }
    if ((command->response_mask & hub_bit) != 0U) {
        ++controller->diagnostics.ack_duplicates;
        return BT_CONTROLLER_OK;
    }

    command->response_mask |= hub_bit;
    if ((ack.result == BT_CAN_ACK_OK) ||
        ((controller->state == BT_CONTROLLER_CANCELING_START) &&
         (ack.command_kind == BT_CAN_ID_STOP) &&
         (ack.result == BT_CAN_ACK_CONFLICT) && (ack.context == 0U))) {
        command->ok_mask |= hub_bit;
    } else {
        command->failure_mask |= hub_bit;
        command->last_failure_result = ack.result;
        command->last_failure_hub = hub_id;
        command->last_failure_context = ack.context;
    }

    if (command->response_mask != command->expected_mask) {
        return BT_CONTROLLER_OK;
    }

    if (command->kind == BT_CAN_ID_START) {
        const bool failed = command->failure_mask != 0U;
        command->active = false;
        if (failed) {
            bt_cancel_partial_start(controller, now_ms);
        } else {
            controller->activation_pending = true;
        }
    } else if (command->kind == BT_CAN_ID_STOP) {
        const bool failed = command->failure_mask != 0U;
        command->active = false;
        if (failed) {
            controller->state = BT_CONTROLLER_FAULT;
        } else {
            bt_flush_all_samples(controller, now_ms, true);
            bt_reset_session(controller, now_ms);
        }
    }
    return BT_CONTROLLER_OK;
}

void bt_controller_init(bt_main_controller_t *controller,
                        uint8_t required_hub_mask,
                        uint32_t now_ms,
                        bt_controller_tx_callback_t tx_callback,
                        bt_controller_sample_callback_t sample_callback,
                        bt_controller_event_callback_t event_callback,
                        void *callback_context)
{
    if (controller == NULL) {
        return;
    }
    memset(controller, 0, sizeof(*controller));
    controller->state = BT_CONTROLLER_DISCOVERING;
    controller->required_hub_mask =
        (uint8_t)(required_hub_mask & BT_CONTROLLER_ALL_HUBS_MASK);
    if (controller->required_hub_mask == 0U) {
        controller->required_hub_mask = BT_CONTROLLER_ALL_HUBS_MASK;
    }
    controller->next_sync_due_ms = now_ms;
    controller->next_status_due_ms = now_ms;
    controller->tx_callback = tx_callback;
    controller->sample_callback = sample_callback;
    controller->event_callback = event_callback;
    controller->callback_context = callback_context;
}

void bt_controller_tick(bt_main_controller_t *controller, uint32_t now_ms)
{
    if (controller == NULL) {
        return;
    }

    bt_refresh_presence(controller, now_ms);
    bt_flush_all_samples(controller, now_ms, false);

    if (bt_time_reached(now_ms, controller->next_sync_due_ms)) {
        (void)bt_send_sync(controller, now_ms);
    }
    if (bt_time_reached(now_ms, controller->next_status_due_ms)) {
        bt_send_status_request(controller, now_ms);
    }

    if (controller->command.active) {
        bt_controller_command_t *command = &controller->command;

        if (bt_time_reached(now_ms, command->deadline_ms)) {
            const uint8_t kind = command->kind;
            ++controller->diagnostics.command_timeouts;
            command->active = false;
            if (kind == BT_CAN_ID_START) {
                bt_cancel_partial_start(controller, now_ms);
            } else {
                controller->state = BT_CONTROLLER_FAULT;
            }
        } else if ((uint32_t)(now_ms - command->last_send_ms) >=
                   BT_CONTROLLER_COMMAND_RETRY_MS) {
            (void)bt_emit_frame(controller, &command->frame);
            command->last_send_ms = now_ms;
            ++controller->diagnostics.command_retries;
        }
    }
}

void bt_controller_seed_sequences(bt_main_controller_t *controller, uint16_t seed)
{
    if (controller == NULL) {
        return;
    }
    controller->sync_sequence = seed;
    controller->start_sequence = seed;
    controller->stop_sequence = seed;
    controller->status_sequence = seed;
}

bt_controller_result_t bt_controller_ingest(bt_main_controller_t *controller,
                                             const bt_can_frame_t *frame,
                                             uint32_t now_ms)
{
    bt_can_route_t route = {0};
    bt_controller_result_t result = BT_CONTROLLER_OK;

    if ((controller == NULL) || (frame == NULL)) {
        return BT_CONTROLLER_E_NULL;
    }
    ++controller->diagnostics.frames_received;
    if (bt_can_decode_id(frame->id, &route) != BT_CAN_OK) {
        ++controller->diagnostics.invalid_frames;
        return BT_CONTROLLER_E_PROTOCOL;
    }

    switch (route.kind) {
        case BT_CAN_KIND_HEARTBEAT:
            result = bt_process_heartbeat(controller, frame, now_ms);
            break;
        case BT_CAN_KIND_ANCHOR:
            result = bt_process_anchor(controller, frame);
            break;
        case BT_CAN_KIND_EVENT:
            result = bt_process_event(controller, frame, now_ms);
            break;
        case BT_CAN_KIND_ACK:
            result = bt_process_ack(controller, frame, now_ms);
            break;
        case BT_CAN_KIND_SENSOR:
            if (route.sensor_type <= BT_CAN_SENSOR_MAGNETOMETER) {
                result = bt_process_vector(controller, frame, now_ms);
            } else if (route.sensor_type == BT_CAN_SENSOR_STATUS) {
                result = bt_process_sensor_status(controller, frame);
            } else {
                ++controller->diagnostics.unsupported_frames;
            }
            break;
        default:
            ++controller->diagnostics.unsupported_frames;
            break;
    }

    if (result == BT_CONTROLLER_E_PROTOCOL) {
        ++controller->diagnostics.invalid_frames;
    }
    return result;
}

bool bt_controller_can_start(const bt_main_controller_t *controller,
                             bool allow_degraded)
{
    bool state_ok;
    bool hubs_ok;
    bool configuration_ok;

    if (controller == NULL) {
        return false;
    }
    state_ok = (controller->state == BT_CONTROLLER_READY) ||
               (controller->state == BT_CONTROLLER_DISCOVERING);
    hubs_ok = (controller->online_hub_mask & controller->required_hub_mask) ==
              controller->required_hub_mask;
    configuration_ok = controller->commissioning_allow_unverified_configuration ||
        ((controller->configuration_valid_hub_mask &
          controller->required_hub_mask) == controller->required_hub_mask);
    if (!state_ok || !hubs_ok || !configuration_ok) {
        return false;
    }
    return allow_degraded ||
           (controller->sensors_online == bt_expected_sensor_count(controller));
}

bt_controller_result_t bt_controller_start_session(bt_main_controller_t *controller,
                                                    uint32_t session_id,
                                                    bool allow_degraded,
                                                    uint32_t now_ms)
{
    bt_can_start_t start = {0};
    bt_can_frame_t frame = {0};
    uint16_t sequence;

    if (controller == NULL) {
        return BT_CONTROLLER_E_NULL;
    }
    if ((controller->state != BT_CONTROLLER_READY) &&
        (controller->state != BT_CONTROLLER_DISCOVERING)) {
        return BT_CONTROLLER_E_STATE;
    }
    if ((controller->online_hub_mask & controller->required_hub_mask) !=
        controller->required_hub_mask) {
        return BT_CONTROLLER_E_HUBS_MISSING;
    }
    if (!controller->commissioning_allow_unverified_configuration &&
        ((controller->configuration_valid_hub_mask &
          controller->required_hub_mask) != controller->required_hub_mask)) {
        return BT_CONTROLLER_E_CONFIGURATION;
    }
    if (!allow_degraded &&
        (controller->sensors_online != bt_expected_sensor_count(controller))) {
        return BT_CONTROLLER_E_SENSORS_MISSING;
    }

    sequence = (uint16_t)(controller->start_sequence + 1U);
    start.session_id = session_id;
    start.command_sequence = sequence;
    start.profile = BT_CAN_PROFILE_BASELINE;
    start.flags = allow_degraded ? BT_CAN_START_ALLOW_DEGRADED : 0U;
    if (bt_can_pack_start(&start, &frame) != BT_CAN_OK) {
        return BT_CONTROLLER_E_PROTOCOL;
    }

    controller->session_id = session_id;
    controller->session_degraded =
        controller->sensors_online != bt_expected_sensor_count(controller);
    controller->start_sequence = sequence;
    bt_prepare_command(&controller->command, BT_CAN_ID_START, sequence,
                       controller->required_hub_mask, &frame, now_ms);
    controller->state = BT_CONTROLLER_ARMING;
    if (!bt_emit_frame(controller, &frame)) {
        controller->command.active = false;
        bt_reset_session(controller, now_ms);
        return BT_CONTROLLER_E_TRANSPORT;
    }
    return BT_CONTROLLER_OK;
}

void bt_controller_set_commissioning_mode(bt_main_controller_t *controller,
                                          bool allow_unverified_configuration)
{
    if (controller != NULL) {
        controller->commissioning_allow_unverified_configuration =
            allow_unverified_configuration;
    }
}

bt_controller_result_t bt_controller_stop_session(bt_main_controller_t *controller,
                                                   uint32_t now_ms)
{
    if (controller == NULL) {
        return BT_CONTROLLER_E_NULL;
    }
    if (controller->state != BT_CONTROLLER_RECORDING) {
        return BT_CONTROLLER_E_STATE;
    }
    if (!bt_send_stop_command(controller, controller->required_hub_mask,
                              now_ms, BT_CONTROLLER_STOPPING)) {
        return BT_CONTROLLER_E_PROTOCOL;
    }
    return BT_CONTROLLER_OK;
}

const char *bt_controller_state_name(bt_controller_state_t state)
{
    switch (state) {
        case BT_CONTROLLER_DISCOVERING:
            return "DISCOVERING";
        case BT_CONTROLLER_READY:
            return "READY";
        case BT_CONTROLLER_ARMING:
            return "ARMING";
        case BT_CONTROLLER_RECORDING:
            return "RECORDING";
        case BT_CONTROLLER_STOPPING:
            return "STOPPING";
        case BT_CONTROLLER_CANCELING_START:
            return "CANCELING_START";
        case BT_CONTROLLER_FAULT:
            return "FAULT";
        default:
            return "UNKNOWN";
    }
}
