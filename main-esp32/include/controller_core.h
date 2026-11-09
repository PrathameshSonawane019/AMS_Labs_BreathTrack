#ifndef BREATHTRACK_CONTROLLER_CORE_H
#define BREATHTRACK_CONTROLLER_CORE_H

#include <stdbool.h>
#include <stdint.h>

#include "breathtrack_can.h"
#include "breathtrack_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BT_CONTROLLER_ALL_HUBS_MASK 0x0FU
#define BT_CONTROLLER_SYNC_PERIOD_MS 100U
#define BT_CONTROLLER_DISCOVERY_REQUEST_MS 1000U
#ifndef BT_CONTROLLER_STATUS_REQUEST_MS
#define BT_CONTROLLER_STATUS_REQUEST_MS 300000U
#endif
#define BT_CONTROLLER_COMMAND_RETRY_MS 250U
#define BT_CONTROLLER_COMMAND_TIMEOUT_MS 2000U
#define BT_CONTROLLER_HEARTBEAT_TIMEOUT_MS 2500U
#define BT_CONTROLLER_AGGREGATE_FLUSH_MS 30U
#define BT_CONTROLLER_BUCKETS_PER_SENSOR 4U

typedef enum {
    BT_CONTROLLER_DISCOVERING = 0,
    BT_CONTROLLER_READY,
    BT_CONTROLLER_ARMING,
    BT_CONTROLLER_RECORDING,
    BT_CONTROLLER_STOPPING,
    BT_CONTROLLER_CANCELING_START,
    BT_CONTROLLER_FAULT
} bt_controller_state_t;

typedef enum {
    BT_CONTROLLER_OK = 0,
    BT_CONTROLLER_E_NULL,
    BT_CONTROLLER_E_STATE,
    BT_CONTROLLER_E_HUBS_MISSING,
    BT_CONTROLLER_E_SENSORS_MISSING,
    BT_CONTROLLER_E_PROTOCOL,
    BT_CONTROLLER_E_TRANSPORT,
    BT_CONTROLLER_E_CONFIGURATION
} bt_controller_result_t;

typedef bool (*bt_controller_tx_callback_t)(const bt_can_frame_t *frame, void *context);
typedef void (*bt_controller_sample_callback_t)(const bt_sensor_sample_t *sample,
                                                 void *context);
typedef void (*bt_controller_event_callback_t)(uint8_t hub_id,
                                                const bt_can_event_t *event,
                                                void *context);

typedef struct {
    bool seen;
    bool anchor_seen;
    uint32_t last_heartbeat_ms;
    uint8_t firmware_major;
    uint8_t firmware_minor;
    uint8_t online_mask;
    uint8_t heartbeat_accuracy[BT_CAN_PORT_COUNT];
    uint8_t heartbeat_flags;
    uint8_t uart_error_low;
    uint8_t can_drop_low;
    uint16_t last_anchor_counter;
    uint16_t last_anchor_sync_sequence;
    uint64_t last_anchor_local_us;
    int64_t anchor_offset_us;
    int32_t last_anchor_residual_us;
    uint32_t max_anchor_residual_us;
    uint32_t boot_events;
} bt_controller_hub_status_t;

typedef struct {
    uint32_t frames_received;
    uint32_t invalid_frames;
    uint32_t unsupported_frames;
    uint32_t frames_outside_session;
    uint32_t frames_wrong_epoch;
    uint32_t sync_frames_sent;
    uint32_t status_requests_sent;
    uint32_t status_acks;
    uint32_t status_ack_failures;
    uint32_t tx_failures;
    uint32_t command_retries;
    uint32_t command_timeouts;
    uint32_t ack_duplicates;
    uint32_t ack_unexpected;
    uint32_t anchor_valid;
    uint32_t anchor_invalid;
    uint32_t vector_duplicates;
    uint32_t vector_out_of_order;
    uint32_t vector_missing_reports;
    uint32_t aggregate_incomplete;
    uint32_t aggregate_dropped;
    uint32_t samples_emitted;
    uint32_t hub_boots_during_session;
} bt_controller_diagnostics_t;

typedef struct {
    bool seen;
    uint16_t counter;
} bt_controller_stream_cursor_t;

typedef struct {
    bool used;
    uint8_t have_mask;
    uint16_t counter;
    uint64_t extended_slot;
    uint32_t first_seen_ms;
    int16_t accel[3];
    int16_t gyro[3];
    int16_t mag[3];
} bt_controller_sample_bucket_t;

typedef struct {
    bt_controller_stream_cursor_t streams[3];
    bt_controller_sample_bucket_t buckets[BT_CONTROLLER_BUCKETS_PER_SENSOR];
    bool status_seen;
    bool emitted_seen;
    uint16_t last_emitted_counter;
    uint8_t accel_accuracy;
    uint8_t gyro_accuracy;
    uint8_t mag_accuracy;
    uint8_t status_flags;
} bt_controller_sensor_state_t;

typedef struct {
    bool active;
    uint8_t kind;
    uint8_t expected_mask;
    uint8_t response_mask;
    uint8_t ok_mask;
    uint8_t failure_mask;
    uint8_t last_failure_result;
    uint8_t last_failure_hub;
    uint16_t sequence;
    uint32_t last_failure_context;
    uint32_t last_send_ms;
    uint32_t deadline_ms;
    bt_can_frame_t frame;
} bt_controller_command_t;

typedef struct {
    bt_controller_state_t state;
    uint8_t required_hub_mask;
    uint8_t seen_hub_mask;
    uint8_t online_hub_mask;
    uint8_t configuration_valid_hub_mask;
    uint8_t epoch_valid_hub_mask;
    uint8_t sensors_online;
    bool session_degraded;
    bool commissioning_allow_unverified_configuration;
    bool activation_pending;
    uint32_t session_id;
    uint16_t sync_sequence;
    uint16_t activation_sync_sequence;
    uint32_t activation_main_time_ms;
    uint64_t activation_main_time_us;
    uint32_t next_sync_due_ms;
    uint32_t next_status_due_ms;
    uint16_t start_sequence;
    uint16_t stop_sequence;
    uint16_t status_sequence;
    uint8_t status_ack_mask;
    bool hub_slot_seen[BT_CAN_HUB_COUNT];
    uint64_t hub_latest_slot[BT_CAN_HUB_COUNT];
    bt_controller_hub_status_t hubs[BT_CAN_HUB_COUNT];
    bt_controller_sensor_state_t sensors[BT_CAN_HUB_COUNT * BT_CAN_PORT_COUNT];
    bt_controller_command_t command;
    bt_controller_diagnostics_t diagnostics;
    bt_controller_tx_callback_t tx_callback;
    bt_controller_sample_callback_t sample_callback;
    bt_controller_event_callback_t event_callback;
    void *callback_context;
} bt_main_controller_t;

void bt_controller_init(bt_main_controller_t *controller,
                        uint8_t required_hub_mask,
                        uint32_t now_ms,
                        bt_controller_tx_callback_t tx_callback,
                        bt_controller_sample_callback_t sample_callback,
                        bt_controller_event_callback_t event_callback,
                        void *callback_context);

void bt_controller_tick(bt_main_controller_t *controller, uint32_t now_ms);
void bt_controller_seed_sequences(bt_main_controller_t *controller, uint16_t seed);
void bt_controller_set_commissioning_mode(bt_main_controller_t *controller,
                                          bool allow_unverified_configuration);
bt_controller_result_t bt_controller_ingest(bt_main_controller_t *controller,
                                             const bt_can_frame_t *frame,
                                             uint32_t now_ms);
bt_controller_result_t bt_controller_start_session(bt_main_controller_t *controller,
                                                    uint32_t session_id,
                                                    bool allow_degraded,
                                                    uint32_t now_ms);
bt_controller_result_t bt_controller_stop_session(bt_main_controller_t *controller,
                                                   uint32_t now_ms);
bool bt_controller_can_start(const bt_main_controller_t *controller, bool allow_degraded);
const char *bt_controller_state_name(bt_controller_state_t state);

#ifdef __cplusplus
}
#endif

#endif
