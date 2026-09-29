#ifndef BREATHTRACK_CAN_H
#define BREATHTRACK_CAN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BT_CAN_PROTOCOL_VERSION 1u
#define BT_CAN_FRAME_LENGTH 8u
#define BT_CAN_HUB_COUNT 4u
#define BT_CAN_PORT_COUNT 3u
#define BT_CAN_SENSOR_TYPE_COUNT 8u
#define BT_CAN_NO_HUB 0xFFu
#define BT_CAN_NO_PORT 0xFFu

#define BT_CAN_ID_SYNC 0x020u
#define BT_CAN_ID_START 0x021u
#define BT_CAN_ID_STOP 0x022u
#define BT_CAN_ID_STATUS_REQUEST 0x023u
#define BT_CAN_ID_CONFIG_BASE 0x030u
#define BT_CAN_ID_HEARTBEAT_BASE 0x040u
#define BT_CAN_ID_ANCHOR_BASE 0x050u
#define BT_CAN_ID_EVENT_BASE 0x060u
#define BT_CAN_ID_ACK_BASE 0x070u
#define BT_CAN_ID_SENSOR_BASE 0x100u
#define BT_CAN_HUB_ID_STRIDE 0x020u
#define BT_CAN_PORT_ID_STRIDE 0x008u
#define BT_CAN_MAX_STANDARD_ID 0x7FFu
#define BT_CAN_MAX_SENSOR_ID 0x177u

#define BT_CAN_SENSOR_ACCELEROMETER 0u
#define BT_CAN_SENSOR_GYROSCOPE 1u
#define BT_CAN_SENSOR_MAGNETOMETER 2u
#define BT_CAN_SENSOR_ROTATION_A 3u
#define BT_CAN_SENSOR_ROTATION_B 4u
#define BT_CAN_SENSOR_STATUS 5u
#define BT_CAN_SENSOR_RAW_DEBUG 6u
#define BT_CAN_SENSOR_RESERVED 7u

#define BT_CAN_SYNC_TIME_VALID 0x01u
#define BT_CAN_SYNC_SESSION_ACTIVE 0x02u
#define BT_CAN_SYNC_DISCONTINUITY 0x04u
#define BT_CAN_SYNC_FLAGS_MASK 0x07u

#define BT_CAN_START_ALLOW_DEGRADED 0x01u
#define BT_CAN_START_FLAGS_MASK 0x01u
#define BT_CAN_PROFILE_BASELINE 0u
#define BT_CAN_STOP_DRAIN_BEFORE_ACK 0u

#define BT_CAN_STATUS_SEND_HEARTBEAT 0x01u
#define BT_CAN_STATUS_SEND_SENSOR_STATUS 0x02u
#define BT_CAN_STATUS_RESPONSE_MASK 0x03u

#define BT_CAN_HEARTBEAT_SYNCED 0x01u
#define BT_CAN_HEARTBEAT_RECORDING 0x02u
#define BT_CAN_HEARTBEAT_BUS_OFF_HISTORY 0x04u
#define BT_CAN_HEARTBEAT_WATCHDOG_RESET_HISTORY 0x08u
#define BT_CAN_HEARTBEAT_CONFIG_VALID 0x10u
#define BT_CAN_HEARTBEAT_ERROR_PASSIVE 0x20u
#define BT_CAN_HEARTBEAT_SATURATION_HISTORY 0x40u
#define BT_CAN_HEARTBEAT_TIMING_DEGRADED 0x80u
#define BT_CAN_HEARTBEAT_FLAGS_MASK 0xFFu

#define BT_CAN_EVENT_STATE_ENTERED 0x01u
#define BT_CAN_EVENT_LATCHED 0x02u
#define BT_CAN_EVENT_DATA_LOSS 0x04u
#define BT_CAN_EVENT_FLAGS_MASK 0x07u
#define BT_CAN_EVENT_HUB_PORT 0xFFu

#define BT_CAN_SENSOR_ONLINE 0x01u
#define BT_CAN_SENSOR_INITIALIZING 0x02u
#define BT_CAN_SENSOR_STALE 0x04u
#define BT_CAN_SENSOR_UART_ERROR 0x08u
#define BT_CAN_SENSOR_PARSER_ERROR 0x10u
#define BT_CAN_SENSOR_RESET_ATTEMPTED 0x20u
#define BT_CAN_SENSOR_SATURATED 0x40u
#define BT_CAN_SENSOR_TIMING_ESTIMATED 0x80u
#define BT_CAN_SENSOR_FLAGS_MASK 0xFFu

typedef enum {
    BT_CAN_OK = 0,
    BT_CAN_E_NULL,
    BT_CAN_E_RANGE,
    BT_CAN_E_ID,
    BT_CAN_E_LENGTH,
    BT_CAN_E_TYPE,
    BT_CAN_E_RESERVED
} bt_can_result_t;

typedef enum {
    BT_CAN_KIND_INVALID = 0,
    BT_CAN_KIND_SYNC,
    BT_CAN_KIND_START,
    BT_CAN_KIND_STOP,
    BT_CAN_KIND_STATUS_REQUEST,
    BT_CAN_KIND_CONFIG,
    BT_CAN_KIND_HEARTBEAT,
    BT_CAN_KIND_ANCHOR,
    BT_CAN_KIND_EVENT,
    BT_CAN_KIND_ACK,
    BT_CAN_KIND_SENSOR
} bt_can_kind_t;

typedef enum {
    BT_CAN_ACK_OK = 0,
    BT_CAN_ACK_INVALID = 1,
    BT_CAN_ACK_BUSY = 2,
    BT_CAN_ACK_UNSUPPORTED = 3,
    BT_CAN_ACK_CONFLICT = 4,
    BT_CAN_ACK_INTERNAL_ERROR = 5
} bt_can_ack_result_t;

typedef enum {
    BT_CAN_SEVERITY_INFO = 0,
    BT_CAN_SEVERITY_WARNING = 1,
    BT_CAN_SEVERITY_ERROR = 2,
    BT_CAN_SEVERITY_FATAL = 3
} bt_can_severity_t;

typedef enum {
    BT_CAN_EVENT_SENSOR_TIMEOUT = 1,
    BT_CAN_EVENT_SENSOR_RESET_ATTEMPTED = 2,
    BT_CAN_EVENT_SENSOR_RECOVERED = 3,
    BT_CAN_EVENT_UART_PARSER_THRESHOLD = 4,
    BT_CAN_EVENT_CAN_BUS_OFF = 5,
    BT_CAN_EVENT_CAN_RECOVERED = 6,
    BT_CAN_EVENT_CONFIG_INVALID = 7,
    BT_CAN_EVENT_WATCHDOG_RESET_HISTORY = 8,
    BT_CAN_EVENT_HUB_BOOT_RESET_CAUSE = 9
} bt_can_event_code_t;

typedef struct {
    /* Driver adapters must reject extended, RTR, FD and non-8-byte frames
     * before normalizing them into this transport-independent structure. */
    uint16_t id;
    uint8_t length;
    uint8_t data[BT_CAN_FRAME_LENGTH];
} bt_can_frame_t;

typedef struct {
    bt_can_kind_t kind;
    uint8_t hub_id;
    uint8_t port_id;
    uint8_t sensor_type;
} bt_can_route_t;

typedef struct { uint32_t main_time_ms; uint16_t sync_sequence; uint8_t flags; } bt_can_sync_t;
typedef struct { uint32_t session_id; uint16_t command_sequence; uint8_t profile; uint8_t flags; } bt_can_start_t;
typedef struct { uint32_t session_id; uint16_t command_sequence; uint8_t shutdown_policy; } bt_can_stop_t;
typedef struct { uint16_t command_sequence; uint8_t response_mask; } bt_can_status_request_t;
typedef struct { uint8_t opcode; uint16_t command_sequence; uint32_t value; } bt_can_config_t;
typedef struct {
    uint8_t firmware_major;
    uint8_t firmware_minor;
    uint8_t online_mask;
    uint8_t packed_accuracy;
    uint8_t uart_error_low;
    uint8_t can_drop_low;
    uint8_t flags;
} bt_can_heartbeat_t;
typedef struct { uint16_t sample_counter; uint32_t local_time_us; uint16_t sync_sequence; } bt_can_anchor_t;
typedef struct {
    uint8_t event_code;
    uint8_t port_id;
    uint16_t sample_counter;
    uint16_t value;
    uint8_t severity;
    uint8_t flags;
} bt_can_event_t;
typedef struct { uint8_t command_kind; uint8_t result; uint16_t command_sequence; uint32_t context; } bt_can_ack_t;
typedef struct { int16_t x; int16_t y; int16_t z; uint16_t sample_counter; } bt_can_vector_t;
typedef struct {
    uint16_t sample_counter;
    uint8_t accel_accuracy;
    uint8_t gyro_accuracy;
    uint8_t mag_accuracy;
    uint8_t flags;
    uint8_t reset_count_low;
    uint8_t parser_error_low;
} bt_can_sensor_status_t;

bt_can_result_t bt_can_global_sensor_id(uint8_t hub_id, uint8_t port_id, uint8_t *global_id);
bt_can_result_t bt_can_sensor_id(uint8_t hub_id, uint8_t port_id, uint8_t sensor_type, uint16_t *id);
bt_can_result_t bt_can_decode_id(uint16_t id, bt_can_route_t *route);
bt_can_result_t bt_can_pack_accuracy(uint8_t port0, uint8_t port1, uint8_t port2, uint8_t *packed);
bt_can_result_t bt_can_unpack_accuracy(uint8_t packed, uint8_t *port0, uint8_t *port1, uint8_t *port2);

bt_can_result_t bt_can_pack_sync(const bt_can_sync_t *payload, bt_can_frame_t *frame);
bt_can_result_t bt_can_unpack_sync(const bt_can_frame_t *frame, bt_can_sync_t *payload);
bt_can_result_t bt_can_pack_start(const bt_can_start_t *payload, bt_can_frame_t *frame);
bt_can_result_t bt_can_unpack_start(const bt_can_frame_t *frame, bt_can_start_t *payload);
bt_can_result_t bt_can_pack_stop(const bt_can_stop_t *payload, bt_can_frame_t *frame);
bt_can_result_t bt_can_unpack_stop(const bt_can_frame_t *frame, bt_can_stop_t *payload);
bt_can_result_t bt_can_pack_status_request(const bt_can_status_request_t *payload, bt_can_frame_t *frame);
bt_can_result_t bt_can_unpack_status_request(const bt_can_frame_t *frame, bt_can_status_request_t *payload);
bt_can_result_t bt_can_pack_config(uint8_t hub_id, const bt_can_config_t *payload, bt_can_frame_t *frame);
bt_can_result_t bt_can_unpack_config(const bt_can_frame_t *frame, uint8_t *hub_id, bt_can_config_t *payload);
bt_can_result_t bt_can_pack_heartbeat(uint8_t hub_id, const bt_can_heartbeat_t *payload, bt_can_frame_t *frame);
bt_can_result_t bt_can_unpack_heartbeat(const bt_can_frame_t *frame, uint8_t *hub_id, bt_can_heartbeat_t *payload);
bt_can_result_t bt_can_pack_anchor(uint8_t hub_id, const bt_can_anchor_t *payload, bt_can_frame_t *frame);
bt_can_result_t bt_can_unpack_anchor(const bt_can_frame_t *frame, uint8_t *hub_id, bt_can_anchor_t *payload);
bt_can_result_t bt_can_pack_event(uint8_t hub_id, const bt_can_event_t *payload, bt_can_frame_t *frame);
bt_can_result_t bt_can_unpack_event(const bt_can_frame_t *frame, uint8_t *hub_id, bt_can_event_t *payload);
bt_can_result_t bt_can_pack_ack(uint8_t hub_id, const bt_can_ack_t *payload, bt_can_frame_t *frame);
bt_can_result_t bt_can_unpack_ack(const bt_can_frame_t *frame, uint8_t *hub_id, bt_can_ack_t *payload);
bt_can_result_t bt_can_pack_vector(uint8_t hub_id, uint8_t port_id, uint8_t sensor_type,
                                   const bt_can_vector_t *payload, bt_can_frame_t *frame);
bt_can_result_t bt_can_unpack_vector(const bt_can_frame_t *frame, bt_can_route_t *route,
                                     bt_can_vector_t *payload);
bt_can_result_t bt_can_pack_sensor_status(uint8_t hub_id, uint8_t port_id,
                                          const bt_can_sensor_status_t *payload,
                                          bt_can_frame_t *frame);
bt_can_result_t bt_can_unpack_sensor_status(const bt_can_frame_t *frame, bt_can_route_t *route,
                                            bt_can_sensor_status_t *payload);

#ifdef __cplusplus
}
#endif

#endif
