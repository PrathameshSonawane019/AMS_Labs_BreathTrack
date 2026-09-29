#include "breathtrack_can.h"

#include <limits.h>

_Static_assert(CHAR_BIT == 8, "BreathTrack CAN requires 8-bit bytes");
_Static_assert(sizeof(uint8_t) == 1u, "uint8_t must be exactly 8 bits");
_Static_assert(sizeof(uint16_t) == 2u, "uint16_t must be exactly 16 bits");
_Static_assert(sizeof(uint32_t) == 4u, "uint32_t must be exactly 32 bits");
_Static_assert(sizeof(int16_t) == 2u, "int16_t must be exactly 16 bits");
_Static_assert(sizeof(((bt_can_frame_t *)0)->data) == BT_CAN_FRAME_LENGTH,
               "CAN frame payload size mismatch");
_Static_assert(BT_CAN_HUB_COUNT * BT_CAN_PORT_COUNT == 12u,
               "protocol v1 defines exactly 12 logical sensors");
_Static_assert(BT_CAN_PORT_ID_STRIDE == BT_CAN_SENSOR_TYPE_COUNT,
               "each sensor port must own one ID per sensor type");
_Static_assert(BT_CAN_HUB_ID_STRIDE == BT_CAN_PORT_ID_STRIDE * 4u,
               "each hub ID region must include three ports and one reserved gap");
_Static_assert(BT_CAN_ID_SENSOR_BASE +
                       ((BT_CAN_HUB_COUNT - 1u) * BT_CAN_HUB_ID_STRIDE) +
                       ((BT_CAN_PORT_COUNT - 1u) * BT_CAN_PORT_ID_STRIDE) +
                       (BT_CAN_SENSOR_TYPE_COUNT - 1u) ==
                   BT_CAN_MAX_SENSOR_ID,
               "maximum sensor CAN-ID is inconsistent with the ID formula");
_Static_assert(BT_CAN_MAX_SENSOR_ID <= BT_CAN_MAX_STANDARD_ID,
               "protocol IDs must fit in an 11-bit CAN identifier");

static void bt_write_u16_le(uint8_t *destination, uint16_t value)
{
    destination[0] = (uint8_t)(value & 0x00FFu);
    destination[1] = (uint8_t)((value >> 8u) & 0x00FFu);
}

static void bt_write_u32_le(uint8_t *destination, uint32_t value)
{
    destination[0] = (uint8_t)(value & UINT32_C(0x000000FF));
    destination[1] = (uint8_t)((value >> 8u) & UINT32_C(0x000000FF));
    destination[2] = (uint8_t)((value >> 16u) & UINT32_C(0x000000FF));
    destination[3] = (uint8_t)((value >> 24u) & UINT32_C(0x000000FF));
}

static uint16_t bt_read_u16_le(const uint8_t *source)
{
    return (uint16_t)((uint16_t)source[0] | ((uint16_t)source[1] << 8u));
}

static uint32_t bt_read_u32_le(const uint8_t *source)
{
    return (uint32_t)source[0] |
           ((uint32_t)source[1] << 8u) |
           ((uint32_t)source[2] << 16u) |
           ((uint32_t)source[3] << 24u);
}

static void bt_write_i16_le(uint8_t *destination, int16_t value)
{
    /* Signed-to-unsigned conversion is defined modulo 2^16. */
    bt_write_u16_le(destination, (uint16_t)value);
}

static int16_t bt_read_i16_le(const uint8_t *source)
{
    const uint16_t encoded = bt_read_u16_le(source);

    if (encoded <= (uint16_t)INT16_MAX) {
        return (int16_t)encoded;
    }

    /* The subtraction is performed in int32_t and the result fits int16_t. */
    return (int16_t)((int32_t)encoded - INT32_C(65536));
}

static void bt_initialize_frame(bt_can_frame_t *frame, uint16_t id)
{
    size_t index;

    frame->id = id;
    frame->length = (uint8_t)BT_CAN_FRAME_LENGTH;
    for (index = 0u; index < BT_CAN_FRAME_LENGTH; ++index) {
        frame->data[index] = 0u;
    }
}

static bt_can_result_t bt_validate_fixed_frame(const bt_can_frame_t *frame, uint16_t id)
{
    if (frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if (frame->id != id) {
        return BT_CAN_E_ID;
    }
    if (frame->length != BT_CAN_FRAME_LENGTH) {
        return BT_CAN_E_LENGTH;
    }
    return BT_CAN_OK;
}

static int bt_event_code_is_valid(uint8_t event_code)
{
    return event_code >= (uint8_t)BT_CAN_EVENT_SENSOR_TIMEOUT &&
           event_code <= (uint8_t)BT_CAN_EVENT_HUB_BOOT_RESET_CAUSE;
}

static int bt_ack_kind_is_valid(uint8_t command_kind)
{
    return command_kind == (uint8_t)BT_CAN_ID_START ||
           command_kind == (uint8_t)BT_CAN_ID_STOP ||
           command_kind == (uint8_t)BT_CAN_ID_STATUS_REQUEST ||
           command_kind == (uint8_t)BT_CAN_ID_CONFIG_BASE;
}

bt_can_result_t bt_can_global_sensor_id(uint8_t hub_id, uint8_t port_id, uint8_t *global_id)
{
    if (global_id == NULL) {
        return BT_CAN_E_NULL;
    }
    if (hub_id >= BT_CAN_HUB_COUNT || port_id >= BT_CAN_PORT_COUNT) {
        return BT_CAN_E_RANGE;
    }

    *global_id = (uint8_t)((hub_id * BT_CAN_PORT_COUNT) + port_id);
    return BT_CAN_OK;
}

bt_can_result_t bt_can_sensor_id(uint8_t hub_id, uint8_t port_id, uint8_t sensor_type,
                                 uint16_t *id)
{
    if (id == NULL) {
        return BT_CAN_E_NULL;
    }
    if (hub_id >= BT_CAN_HUB_COUNT || port_id >= BT_CAN_PORT_COUNT) {
        return BT_CAN_E_RANGE;
    }
    if (sensor_type >= BT_CAN_SENSOR_TYPE_COUNT) {
        return BT_CAN_E_TYPE;
    }

    *id = (uint16_t)(BT_CAN_ID_SENSOR_BASE +
                     ((uint16_t)hub_id * BT_CAN_HUB_ID_STRIDE) +
                     ((uint16_t)port_id * BT_CAN_PORT_ID_STRIDE) +
                     sensor_type);
    return BT_CAN_OK;
}

bt_can_result_t bt_can_decode_id(uint16_t id, bt_can_route_t *route)
{
    bt_can_route_t decoded = {
        BT_CAN_KIND_INVALID,
        BT_CAN_NO_HUB,
        BT_CAN_NO_PORT,
        BT_CAN_SENSOR_RESERVED
    };

    if (route == NULL) {
        return BT_CAN_E_NULL;
    }
    if (id > BT_CAN_MAX_STANDARD_ID) {
        return BT_CAN_E_ID;
    }

    switch (id) {
    case BT_CAN_ID_SYNC:
        decoded.kind = BT_CAN_KIND_SYNC;
        break;
    case BT_CAN_ID_START:
        decoded.kind = BT_CAN_KIND_START;
        break;
    case BT_CAN_ID_STOP:
        decoded.kind = BT_CAN_KIND_STOP;
        break;
    case BT_CAN_ID_STATUS_REQUEST:
        decoded.kind = BT_CAN_KIND_STATUS_REQUEST;
        break;
    default:
        if (id >= BT_CAN_ID_CONFIG_BASE &&
            id < BT_CAN_ID_CONFIG_BASE + BT_CAN_HUB_COUNT) {
            decoded.kind = BT_CAN_KIND_CONFIG;
            decoded.hub_id = (uint8_t)(id - BT_CAN_ID_CONFIG_BASE);
        } else if (id >= BT_CAN_ID_HEARTBEAT_BASE &&
                   id < BT_CAN_ID_HEARTBEAT_BASE + BT_CAN_HUB_COUNT) {
            decoded.kind = BT_CAN_KIND_HEARTBEAT;
            decoded.hub_id = (uint8_t)(id - BT_CAN_ID_HEARTBEAT_BASE);
        } else if (id >= BT_CAN_ID_ANCHOR_BASE &&
                   id < BT_CAN_ID_ANCHOR_BASE + BT_CAN_HUB_COUNT) {
            decoded.kind = BT_CAN_KIND_ANCHOR;
            decoded.hub_id = (uint8_t)(id - BT_CAN_ID_ANCHOR_BASE);
        } else if (id >= BT_CAN_ID_EVENT_BASE &&
                   id < BT_CAN_ID_EVENT_BASE + BT_CAN_HUB_COUNT) {
            decoded.kind = BT_CAN_KIND_EVENT;
            decoded.hub_id = (uint8_t)(id - BT_CAN_ID_EVENT_BASE);
        } else if (id >= BT_CAN_ID_ACK_BASE &&
                   id < BT_CAN_ID_ACK_BASE + BT_CAN_HUB_COUNT) {
            decoded.kind = BT_CAN_KIND_ACK;
            decoded.hub_id = (uint8_t)(id - BT_CAN_ID_ACK_BASE);
        } else if (id >= BT_CAN_ID_SENSOR_BASE && id <= BT_CAN_MAX_SENSOR_ID) {
            const uint16_t relative = (uint16_t)(id - BT_CAN_ID_SENSOR_BASE);
            const uint16_t hub_offset = (uint16_t)(relative % BT_CAN_HUB_ID_STRIDE);

            if (hub_offset >= BT_CAN_PORT_COUNT * BT_CAN_PORT_ID_STRIDE) {
                return BT_CAN_E_ID;
            }

            decoded.kind = BT_CAN_KIND_SENSOR;
            decoded.hub_id = (uint8_t)(relative / BT_CAN_HUB_ID_STRIDE);
            decoded.port_id = (uint8_t)(hub_offset / BT_CAN_PORT_ID_STRIDE);
            decoded.sensor_type = (uint8_t)(hub_offset % BT_CAN_PORT_ID_STRIDE);
        } else {
            return BT_CAN_E_ID;
        }
        break;
    }

    *route = decoded;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_accuracy(uint8_t port0, uint8_t port1, uint8_t port2,
                                     uint8_t *packed)
{
    if (packed == NULL) {
        return BT_CAN_E_NULL;
    }
    if (port0 > 3u || port1 > 3u || port2 > 3u) {
        return BT_CAN_E_RANGE;
    }

    *packed = (uint8_t)(port0 | ((uint8_t)(port1 << 2u)) |
                        ((uint8_t)(port2 << 4u)));
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_accuracy(uint8_t packed, uint8_t *port0, uint8_t *port1,
                                       uint8_t *port2)
{
    if (port0 == NULL || port1 == NULL || port2 == NULL) {
        return BT_CAN_E_NULL;
    }
    if ((packed & 0xC0u) != 0u) {
        return BT_CAN_E_RESERVED;
    }

    *port0 = (uint8_t)(packed & 0x03u);
    *port1 = (uint8_t)((packed >> 2u) & 0x03u);
    *port2 = (uint8_t)((packed >> 4u) & 0x03u);
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_sync(const bt_can_sync_t *payload, bt_can_frame_t *frame)
{
    if (payload == NULL || frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if ((payload->flags & (UINT8_MAX ^ BT_CAN_SYNC_FLAGS_MASK)) != 0u) {
        return BT_CAN_E_RESERVED;
    }

    bt_initialize_frame(frame, BT_CAN_ID_SYNC);
    bt_write_u32_le(&frame->data[0], payload->main_time_ms);
    bt_write_u16_le(&frame->data[4], payload->sync_sequence);
    frame->data[6] = (uint8_t)BT_CAN_PROTOCOL_VERSION;
    frame->data[7] = payload->flags;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_sync(const bt_can_frame_t *frame, bt_can_sync_t *payload)
{
    bt_can_sync_t decoded;
    bt_can_result_t result;

    if (payload == NULL) {
        return BT_CAN_E_NULL;
    }
    result = bt_validate_fixed_frame(frame, BT_CAN_ID_SYNC);
    if (result != BT_CAN_OK) {
        return result;
    }
    if (frame->data[6] != BT_CAN_PROTOCOL_VERSION) {
        return BT_CAN_E_TYPE;
    }
    if ((frame->data[7] & (UINT8_MAX ^ BT_CAN_SYNC_FLAGS_MASK)) != 0u) {
        return BT_CAN_E_RESERVED;
    }

    decoded.main_time_ms = bt_read_u32_le(&frame->data[0]);
    decoded.sync_sequence = bt_read_u16_le(&frame->data[4]);
    decoded.flags = frame->data[7];
    *payload = decoded;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_start(const bt_can_start_t *payload, bt_can_frame_t *frame)
{
    if (payload == NULL || frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if (payload->profile != BT_CAN_PROFILE_BASELINE) {
        return BT_CAN_E_TYPE;
    }
    if ((payload->flags & (UINT8_MAX ^ BT_CAN_START_FLAGS_MASK)) != 0u) {
        return BT_CAN_E_RESERVED;
    }

    bt_initialize_frame(frame, BT_CAN_ID_START);
    bt_write_u32_le(&frame->data[0], payload->session_id);
    bt_write_u16_le(&frame->data[4], payload->command_sequence);
    frame->data[6] = payload->profile;
    frame->data[7] = payload->flags;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_start(const bt_can_frame_t *frame, bt_can_start_t *payload)
{
    bt_can_start_t decoded;
    bt_can_result_t result;

    if (payload == NULL) {
        return BT_CAN_E_NULL;
    }
    result = bt_validate_fixed_frame(frame, BT_CAN_ID_START);
    if (result != BT_CAN_OK) {
        return result;
    }
    if (frame->data[6] != BT_CAN_PROFILE_BASELINE) {
        return BT_CAN_E_TYPE;
    }
    if ((frame->data[7] & (UINT8_MAX ^ BT_CAN_START_FLAGS_MASK)) != 0u) {
        return BT_CAN_E_RESERVED;
    }

    decoded.session_id = bt_read_u32_le(&frame->data[0]);
    decoded.command_sequence = bt_read_u16_le(&frame->data[4]);
    decoded.profile = frame->data[6];
    decoded.flags = frame->data[7];
    *payload = decoded;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_stop(const bt_can_stop_t *payload, bt_can_frame_t *frame)
{
    if (payload == NULL || frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if (payload->shutdown_policy != BT_CAN_STOP_DRAIN_BEFORE_ACK) {
        return BT_CAN_E_TYPE;
    }

    bt_initialize_frame(frame, BT_CAN_ID_STOP);
    bt_write_u32_le(&frame->data[0], payload->session_id);
    bt_write_u16_le(&frame->data[4], payload->command_sequence);
    frame->data[6] = payload->shutdown_policy;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_stop(const bt_can_frame_t *frame, bt_can_stop_t *payload)
{
    bt_can_stop_t decoded;
    bt_can_result_t result;

    if (payload == NULL) {
        return BT_CAN_E_NULL;
    }
    result = bt_validate_fixed_frame(frame, BT_CAN_ID_STOP);
    if (result != BT_CAN_OK) {
        return result;
    }
    if (frame->data[6] != BT_CAN_STOP_DRAIN_BEFORE_ACK) {
        return BT_CAN_E_TYPE;
    }
    if (frame->data[7] != 0u) {
        return BT_CAN_E_RESERVED;
    }

    decoded.session_id = bt_read_u32_le(&frame->data[0]);
    decoded.command_sequence = bt_read_u16_le(&frame->data[4]);
    decoded.shutdown_policy = frame->data[6];
    *payload = decoded;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_status_request(const bt_can_status_request_t *payload,
                                           bt_can_frame_t *frame)
{
    if (payload == NULL || frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if ((payload->response_mask & (UINT8_MAX ^ BT_CAN_STATUS_RESPONSE_MASK)) != 0u) {
        return BT_CAN_E_RESERVED;
    }

    bt_initialize_frame(frame, BT_CAN_ID_STATUS_REQUEST);
    bt_write_u16_le(&frame->data[0], payload->command_sequence);
    frame->data[2] = payload->response_mask;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_status_request(const bt_can_frame_t *frame,
                                             bt_can_status_request_t *payload)
{
    bt_can_status_request_t decoded;
    bt_can_result_t result;
    size_t index;

    if (payload == NULL) {
        return BT_CAN_E_NULL;
    }
    result = bt_validate_fixed_frame(frame, BT_CAN_ID_STATUS_REQUEST);
    if (result != BT_CAN_OK) {
        return result;
    }
    if ((frame->data[2] & (UINT8_MAX ^ BT_CAN_STATUS_RESPONSE_MASK)) != 0u) {
        return BT_CAN_E_RESERVED;
    }
    for (index = 3u; index < BT_CAN_FRAME_LENGTH; ++index) {
        if (frame->data[index] != 0u) {
            return BT_CAN_E_RESERVED;
        }
    }

    decoded.command_sequence = bt_read_u16_le(&frame->data[0]);
    decoded.response_mask = frame->data[2];
    *payload = decoded;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_config(uint8_t hub_id, const bt_can_config_t *payload,
                                   bt_can_frame_t *frame)
{
    if (payload == NULL || frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if (hub_id >= BT_CAN_HUB_COUNT) {
        return BT_CAN_E_RANGE;
    }

    bt_initialize_frame(frame, (uint16_t)(BT_CAN_ID_CONFIG_BASE + hub_id));
    frame->data[0] = payload->opcode;
    bt_write_u16_le(&frame->data[2], payload->command_sequence);
    bt_write_u32_le(&frame->data[4], payload->value);
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_config(const bt_can_frame_t *frame, uint8_t *hub_id,
                                     bt_can_config_t *payload)
{
    bt_can_config_t decoded;
    bt_can_route_t route;
    bt_can_result_t result;

    if (frame == NULL || hub_id == NULL || payload == NULL) {
        return BT_CAN_E_NULL;
    }
    result = bt_can_decode_id(frame->id, &route);
    if (result != BT_CAN_OK) {
        return result;
    }
    if (route.kind != BT_CAN_KIND_CONFIG) {
        return BT_CAN_E_TYPE;
    }
    if (frame->length != BT_CAN_FRAME_LENGTH) {
        return BT_CAN_E_LENGTH;
    }
    if (frame->data[1] != 0u) {
        return BT_CAN_E_RESERVED;
    }

    decoded.opcode = frame->data[0];
    decoded.command_sequence = bt_read_u16_le(&frame->data[2]);
    decoded.value = bt_read_u32_le(&frame->data[4]);
    *hub_id = route.hub_id;
    *payload = decoded;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_heartbeat(uint8_t hub_id, const bt_can_heartbeat_t *payload,
                                      bt_can_frame_t *frame)
{
    if (payload == NULL || frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if (hub_id >= BT_CAN_HUB_COUNT) {
        return BT_CAN_E_RANGE;
    }
    if ((payload->online_mask & 0xF8u) != 0u ||
        (payload->packed_accuracy & 0xC0u) != 0u) {
        return BT_CAN_E_RESERVED;
    }

    bt_initialize_frame(frame, (uint16_t)(BT_CAN_ID_HEARTBEAT_BASE + hub_id));
    frame->data[0] = payload->firmware_major;
    frame->data[1] = payload->firmware_minor;
    frame->data[2] = (uint8_t)BT_CAN_PROTOCOL_VERSION;
    frame->data[3] = payload->online_mask;
    frame->data[4] = payload->packed_accuracy;
    frame->data[5] = payload->uart_error_low;
    frame->data[6] = payload->can_drop_low;
    frame->data[7] = payload->flags;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_heartbeat(const bt_can_frame_t *frame, uint8_t *hub_id,
                                        bt_can_heartbeat_t *payload)
{
    bt_can_heartbeat_t decoded;
    bt_can_route_t route;
    bt_can_result_t result;

    if (frame == NULL || hub_id == NULL || payload == NULL) {
        return BT_CAN_E_NULL;
    }
    result = bt_can_decode_id(frame->id, &route);
    if (result != BT_CAN_OK) {
        return result;
    }
    if (route.kind != BT_CAN_KIND_HEARTBEAT) {
        return BT_CAN_E_TYPE;
    }
    if (frame->length != BT_CAN_FRAME_LENGTH) {
        return BT_CAN_E_LENGTH;
    }
    if (frame->data[2] != BT_CAN_PROTOCOL_VERSION) {
        return BT_CAN_E_TYPE;
    }
    if ((frame->data[3] & 0xF8u) != 0u ||
        (frame->data[4] & 0xC0u) != 0u) {
        return BT_CAN_E_RESERVED;
    }

    decoded.firmware_major = frame->data[0];
    decoded.firmware_minor = frame->data[1];
    decoded.online_mask = frame->data[3];
    decoded.packed_accuracy = frame->data[4];
    decoded.uart_error_low = frame->data[5];
    decoded.can_drop_low = frame->data[6];
    decoded.flags = frame->data[7];
    *hub_id = route.hub_id;
    *payload = decoded;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_anchor(uint8_t hub_id, const bt_can_anchor_t *payload,
                                   bt_can_frame_t *frame)
{
    if (payload == NULL || frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if (hub_id >= BT_CAN_HUB_COUNT) {
        return BT_CAN_E_RANGE;
    }

    bt_initialize_frame(frame, (uint16_t)(BT_CAN_ID_ANCHOR_BASE + hub_id));
    bt_write_u16_le(&frame->data[0], payload->sample_counter);
    bt_write_u32_le(&frame->data[2], payload->local_time_us);
    bt_write_u16_le(&frame->data[6], payload->sync_sequence);
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_anchor(const bt_can_frame_t *frame, uint8_t *hub_id,
                                     bt_can_anchor_t *payload)
{
    bt_can_anchor_t decoded;
    bt_can_route_t route;
    bt_can_result_t result;

    if (frame == NULL || hub_id == NULL || payload == NULL) {
        return BT_CAN_E_NULL;
    }
    result = bt_can_decode_id(frame->id, &route);
    if (result != BT_CAN_OK) {
        return result;
    }
    if (route.kind != BT_CAN_KIND_ANCHOR) {
        return BT_CAN_E_TYPE;
    }
    if (frame->length != BT_CAN_FRAME_LENGTH) {
        return BT_CAN_E_LENGTH;
    }

    decoded.sample_counter = bt_read_u16_le(&frame->data[0]);
    decoded.local_time_us = bt_read_u32_le(&frame->data[2]);
    decoded.sync_sequence = bt_read_u16_le(&frame->data[6]);
    *hub_id = route.hub_id;
    *payload = decoded;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_event(uint8_t hub_id, const bt_can_event_t *payload,
                                  bt_can_frame_t *frame)
{
    if (payload == NULL || frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if (hub_id >= BT_CAN_HUB_COUNT) {
        return BT_CAN_E_RANGE;
    }
    if (!bt_event_code_is_valid(payload->event_code)) {
        return BT_CAN_E_TYPE;
    }
    if (payload->port_id >= BT_CAN_PORT_COUNT && payload->port_id != BT_CAN_EVENT_HUB_PORT) {
        return BT_CAN_E_RANGE;
    }
    if (payload->severity > (uint8_t)BT_CAN_SEVERITY_FATAL) {
        return BT_CAN_E_RANGE;
    }
    if ((payload->flags & (UINT8_MAX ^ BT_CAN_EVENT_FLAGS_MASK)) != 0u) {
        return BT_CAN_E_RESERVED;
    }

    bt_initialize_frame(frame, (uint16_t)(BT_CAN_ID_EVENT_BASE + hub_id));
    frame->data[0] = payload->event_code;
    frame->data[1] = payload->port_id;
    bt_write_u16_le(&frame->data[2], payload->sample_counter);
    bt_write_u16_le(&frame->data[4], payload->value);
    frame->data[6] = payload->severity;
    frame->data[7] = payload->flags;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_event(const bt_can_frame_t *frame, uint8_t *hub_id,
                                    bt_can_event_t *payload)
{
    bt_can_event_t decoded;
    bt_can_route_t route;
    bt_can_result_t result;

    if (frame == NULL || hub_id == NULL || payload == NULL) {
        return BT_CAN_E_NULL;
    }
    result = bt_can_decode_id(frame->id, &route);
    if (result != BT_CAN_OK) {
        return result;
    }
    if (route.kind != BT_CAN_KIND_EVENT) {
        return BT_CAN_E_TYPE;
    }
    if (frame->length != BT_CAN_FRAME_LENGTH) {
        return BT_CAN_E_LENGTH;
    }
    if (!bt_event_code_is_valid(frame->data[0])) {
        return BT_CAN_E_TYPE;
    }
    if (frame->data[1] >= BT_CAN_PORT_COUNT && frame->data[1] != BT_CAN_EVENT_HUB_PORT) {
        return BT_CAN_E_RANGE;
    }
    if (frame->data[6] > (uint8_t)BT_CAN_SEVERITY_FATAL) {
        return BT_CAN_E_RANGE;
    }
    if ((frame->data[7] & (UINT8_MAX ^ BT_CAN_EVENT_FLAGS_MASK)) != 0u) {
        return BT_CAN_E_RESERVED;
    }

    decoded.event_code = frame->data[0];
    decoded.port_id = frame->data[1];
    decoded.sample_counter = bt_read_u16_le(&frame->data[2]);
    decoded.value = bt_read_u16_le(&frame->data[4]);
    decoded.severity = frame->data[6];
    decoded.flags = frame->data[7];
    *hub_id = route.hub_id;
    *payload = decoded;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_ack(uint8_t hub_id, const bt_can_ack_t *payload,
                                bt_can_frame_t *frame)
{
    if (payload == NULL || frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if (hub_id >= BT_CAN_HUB_COUNT) {
        return BT_CAN_E_RANGE;
    }
    if (!bt_ack_kind_is_valid(payload->command_kind)) {
        return BT_CAN_E_TYPE;
    }
    if (payload->result > (uint8_t)BT_CAN_ACK_INTERNAL_ERROR) {
        return BT_CAN_E_RANGE;
    }

    bt_initialize_frame(frame, (uint16_t)(BT_CAN_ID_ACK_BASE + hub_id));
    frame->data[0] = payload->command_kind;
    frame->data[1] = payload->result;
    bt_write_u16_le(&frame->data[2], payload->command_sequence);
    bt_write_u32_le(&frame->data[4], payload->context);
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_ack(const bt_can_frame_t *frame, uint8_t *hub_id,
                                  bt_can_ack_t *payload)
{
    bt_can_ack_t decoded;
    bt_can_route_t route;
    bt_can_result_t result;

    if (frame == NULL || hub_id == NULL || payload == NULL) {
        return BT_CAN_E_NULL;
    }
    result = bt_can_decode_id(frame->id, &route);
    if (result != BT_CAN_OK) {
        return result;
    }
    if (route.kind != BT_CAN_KIND_ACK) {
        return BT_CAN_E_TYPE;
    }
    if (frame->length != BT_CAN_FRAME_LENGTH) {
        return BT_CAN_E_LENGTH;
    }
    if (!bt_ack_kind_is_valid(frame->data[0])) {
        return BT_CAN_E_TYPE;
    }
    if (frame->data[1] > (uint8_t)BT_CAN_ACK_INTERNAL_ERROR) {
        return BT_CAN_E_RANGE;
    }

    decoded.command_kind = frame->data[0];
    decoded.result = frame->data[1];
    decoded.command_sequence = bt_read_u16_le(&frame->data[2]);
    decoded.context = bt_read_u32_le(&frame->data[4]);
    *hub_id = route.hub_id;
    *payload = decoded;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_vector(uint8_t hub_id, uint8_t port_id, uint8_t sensor_type,
                                   const bt_can_vector_t *payload, bt_can_frame_t *frame)
{
    uint16_t id;
    bt_can_result_t result;

    if (payload == NULL || frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if (sensor_type > BT_CAN_SENSOR_MAGNETOMETER) {
        return BT_CAN_E_TYPE;
    }
    result = bt_can_sensor_id(hub_id, port_id, sensor_type, &id);
    if (result != BT_CAN_OK) {
        return result;
    }

    bt_initialize_frame(frame, id);
    bt_write_i16_le(&frame->data[0], payload->x);
    bt_write_i16_le(&frame->data[2], payload->y);
    bt_write_i16_le(&frame->data[4], payload->z);
    bt_write_u16_le(&frame->data[6], payload->sample_counter);
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_vector(const bt_can_frame_t *frame, bt_can_route_t *route,
                                     bt_can_vector_t *payload)
{
    bt_can_vector_t decoded;
    bt_can_route_t decoded_route;
    bt_can_result_t result;

    if (frame == NULL || route == NULL || payload == NULL) {
        return BT_CAN_E_NULL;
    }
    result = bt_can_decode_id(frame->id, &decoded_route);
    if (result != BT_CAN_OK) {
        return result;
    }
    if (decoded_route.kind != BT_CAN_KIND_SENSOR ||
        decoded_route.sensor_type > BT_CAN_SENSOR_MAGNETOMETER) {
        return BT_CAN_E_TYPE;
    }
    if (frame->length != BT_CAN_FRAME_LENGTH) {
        return BT_CAN_E_LENGTH;
    }

    decoded.x = bt_read_i16_le(&frame->data[0]);
    decoded.y = bt_read_i16_le(&frame->data[2]);
    decoded.z = bt_read_i16_le(&frame->data[4]);
    decoded.sample_counter = bt_read_u16_le(&frame->data[6]);
    *route = decoded_route;
    *payload = decoded;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_pack_sensor_status(uint8_t hub_id, uint8_t port_id,
                                          const bt_can_sensor_status_t *payload,
                                          bt_can_frame_t *frame)
{
    uint16_t id;
    bt_can_result_t result;

    if (payload == NULL || frame == NULL) {
        return BT_CAN_E_NULL;
    }
    if (payload->accel_accuracy > 3u || payload->gyro_accuracy > 3u ||
        payload->mag_accuracy > 3u) {
        return BT_CAN_E_RANGE;
    }
    result = bt_can_sensor_id(hub_id, port_id, BT_CAN_SENSOR_STATUS, &id);
    if (result != BT_CAN_OK) {
        return result;
    }

    bt_initialize_frame(frame, id);
    bt_write_u16_le(&frame->data[0], payload->sample_counter);
    frame->data[2] = payload->accel_accuracy;
    frame->data[3] = payload->gyro_accuracy;
    frame->data[4] = payload->mag_accuracy;
    frame->data[5] = payload->flags;
    frame->data[6] = payload->reset_count_low;
    frame->data[7] = payload->parser_error_low;
    return BT_CAN_OK;
}

bt_can_result_t bt_can_unpack_sensor_status(const bt_can_frame_t *frame,
                                            bt_can_route_t *route,
                                            bt_can_sensor_status_t *payload)
{
    bt_can_sensor_status_t decoded;
    bt_can_route_t decoded_route;
    bt_can_result_t result;

    if (frame == NULL || route == NULL || payload == NULL) {
        return BT_CAN_E_NULL;
    }
    result = bt_can_decode_id(frame->id, &decoded_route);
    if (result != BT_CAN_OK) {
        return result;
    }
    if (decoded_route.kind != BT_CAN_KIND_SENSOR ||
        decoded_route.sensor_type != BT_CAN_SENSOR_STATUS) {
        return BT_CAN_E_TYPE;
    }
    if (frame->length != BT_CAN_FRAME_LENGTH) {
        return BT_CAN_E_LENGTH;
    }
    if (frame->data[2] > 3u || frame->data[3] > 3u || frame->data[4] > 3u) {
        return BT_CAN_E_RANGE;
    }
    decoded.sample_counter = bt_read_u16_le(&frame->data[0]);
    decoded.accel_accuracy = frame->data[2];
    decoded.gyro_accuracy = frame->data[3];
    decoded.mag_accuracy = frame->data[4];
    decoded.flags = frame->data[5];
    decoded.reset_count_low = frame->data[6];
    decoded.parser_error_low = frame->data[7];
    *route = decoded_route;
    *payload = decoded;
    return BT_CAN_OK;
}
