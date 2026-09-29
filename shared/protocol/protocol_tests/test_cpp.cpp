#include "breathtrack_can.h"

#include <cstdint>
#include <type_traits>

static_assert(BT_CAN_PROTOCOL_VERSION == 1u, "C++ consumer sees protocol v1");
static_assert(BT_CAN_FRAME_LENGTH == 8u, "Classical CAN payload must be eight bytes");
static_assert(BT_CAN_HEARTBEAT_TIMING_DEGRADED == 0x80u,
              "heartbeat timing quality occupies bit 7");
static_assert(BT_CAN_HEARTBEAT_FLAGS_MASK == 0xFFu,
              "all heartbeat flag bits are assigned in protocol v1");
static_assert(BT_CAN_SENSOR_TIMING_ESTIMATED == 0x80u,
              "sensor timing estimate occupies bit 7");
static_assert(BT_CAN_SENSOR_FLAGS_MASK == 0xFFu,
              "all sensor-status flag bits are assigned in protocol v1");
static_assert(std::is_standard_layout<bt_can_frame_t>::value,
              "the shared frame remains safe to pass through a C API");

int main()
{
    bt_can_vector_t input{};
    bt_can_vector_t output{};
    bt_can_frame_t frame{};
    bt_can_route_t route{};

    input.x = -32768;
    input.y = 32767;
    input.z = -1;
    input.sample_counter = UINT16_C(0xFFFF);

    if (bt_can_pack_vector(3u, 2u, BT_CAN_SENSOR_MAGNETOMETER, &input, &frame)
        != BT_CAN_OK) {
        return 1;
    }
    if (frame.id != UINT16_C(0x172) || frame.length != BT_CAN_FRAME_LENGTH) {
        return 2;
    }
    if (bt_can_unpack_vector(&frame, &route, &output) != BT_CAN_OK) {
        return 3;
    }
    if (route.kind != BT_CAN_KIND_SENSOR || route.hub_id != 3u || route.port_id != 2u
        || route.sensor_type != BT_CAN_SENSOR_MAGNETOMETER) {
        return 4;
    }
    if (output.x != input.x || output.y != input.y || output.z != input.z
        || output.sample_counter != input.sample_counter) {
        return 5;
    }

    bt_can_heartbeat_t heartbeat{};
    bt_can_heartbeat_t decoded_heartbeat{};
    std::uint8_t hub_id = BT_CAN_NO_HUB;

    heartbeat.packed_accuracy = 0x3Fu;
    heartbeat.online_mask = 0x07u;
    heartbeat.flags = BT_CAN_HEARTBEAT_TIMING_DEGRADED;
    if (bt_can_pack_heartbeat(3u, &heartbeat, &frame) != BT_CAN_OK
        || bt_can_unpack_heartbeat(&frame, &hub_id, &decoded_heartbeat) != BT_CAN_OK) {
        return 6;
    }
    if (hub_id != 3u || decoded_heartbeat.flags != BT_CAN_HEARTBEAT_TIMING_DEGRADED) {
        return 7;
    }

    bt_can_sensor_status_t status{};
    bt_can_sensor_status_t decoded_status{};

    status.flags = BT_CAN_SENSOR_TIMING_ESTIMATED;
    if (bt_can_pack_sensor_status(3u, 2u, &status, &frame) != BT_CAN_OK
        || bt_can_unpack_sensor_status(&frame, &route, &decoded_status) != BT_CAN_OK) {
        return 8;
    }
    if (decoded_status.flags != BT_CAN_SENSOR_TIMING_ESTIMATED) {
        return 9;
    }

    return 0;
}
