#ifndef BREATHTRACK_HUB_CORE_H
#define BREATHTRACK_HUB_CORE_H

#include <stdbool.h>
#include <stdint.h>

#include "breathtrack_can.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BT_HUB_CONTROL_QUEUE_CAPACITY 16U
#define BT_HUB_DATA_QUEUE_CAPACITY 64U
#define BT_HUB_HEARTBEAT_PERIOD_MS 1000U
#define BT_HUB_SYNC_PHASE_LIMIT_US 2000L
#define BT_HUB_FIRMWARE_MAJOR 1U
#define BT_HUB_FIRMWARE_MINOR 0U

typedef enum {
    BT_HUB_STATE_IDLE = 0,
    BT_HUB_STATE_ARMED,
    BT_HUB_STATE_RECORDING,
    BT_HUB_STATE_DRAINING,
    BT_HUB_STATE_FAULT
} bt_hub_state_t;

typedef enum {
    BT_HUB_OK = 0,
    BT_HUB_E_NULL,
    BT_HUB_E_PROTOCOL,
    BT_HUB_E_QUEUE_FULL,
    BT_HUB_E_RANGE
} bt_hub_result_t;

typedef struct {
    bool online;
    bool initializing;
    bool stale;
    uint8_t accuracy[3];
    uint8_t latched_flags;
    uint32_t reset_attempts;
    uint32_t parser_errors;
    uint32_t uart_errors;
    uint32_t reported_reset_attempts;
    uint32_t reported_parser_errors;
    uint32_t reported_uart_errors;
    uint32_t last_report_ms[3];
    bool stream_seen[3];
    uint16_t last_stream_counter[3];
} bt_hub_port_status_t;

typedef struct {
    bool valid;
    bool pending;
    uint16_t sequence;
    uint8_t request[BT_CAN_FRAME_LENGTH];
    bt_can_frame_t ack;
} bt_hub_command_cache_t;

typedef struct {
    uint32_t can_rx_frames;
    uint32_t can_rx_invalid;
    uint32_t can_rx_unsupported;
    uint32_t can_tx_control_drops;
    uint32_t can_tx_data_drops;
    uint32_t sensor_reports;
    uint32_t sensor_reports_outside_session;
    uint32_t sensor_reports_duplicate;
    uint32_t sensor_reports_out_of_order;
    uint32_t sync_received;
    uint32_t sync_invalid;
    uint32_t sync_missed;
    uint32_t command_duplicates;
    uint32_t command_conflicts;
    uint32_t bus_off_count;
    uint32_t bus_recovered_count;
    uint32_t saturation_count;
} bt_hub_diagnostics_t;

typedef struct {
    bt_can_frame_t frames[BT_HUB_CONTROL_QUEUE_CAPACITY];
    uint8_t head;
    uint8_t tail;
    uint8_t count;
} bt_hub_control_queue_t;

typedef struct {
    bt_can_frame_t frames[BT_HUB_DATA_QUEUE_CAPACITY];
    uint8_t head;
    uint8_t tail;
    uint8_t count;
} bt_hub_data_queue_t;

typedef struct {
    bt_hub_state_t state;
    uint8_t hub_id;
    bool configuration_valid;
    bool watchdog_reset_history;
    bool bus_off_history;
    bool error_passive;
    bool saturation_history;
    bool synced;
    bool timing_degraded;
    bool boot_event_pending;
    uint16_t reset_cause_compressed;
    uint32_t reset_flags_raw;
    uint32_t session_id;
    uint16_t latest_counter;
    bool latest_counter_seen;
    uint16_t activation_sync_sequence;
    uint32_t sync_beacons_since_activation;
    uint32_t activation_main_time_ms;
    uint32_t activation_local_us;
    uint32_t scheduler_anchor_beacon_index;
    uint32_t scheduler_anchor_local_us;
    uint16_t last_sync_sequence;
    uint32_t last_sync_main_time_ms;
    uint32_t last_sync_local_us;
    bool sync_seen;
    uint32_t next_heartbeat_ms;
    uint32_t bus_off_started_ms;
    bool pending_stop_active;
    uint16_t pending_stop_sequence;
    bt_can_frame_t pending_stop_ack;
    bt_hub_port_status_t ports[BT_CAN_PORT_COUNT];
    bt_hub_command_cache_t command_cache[4];
    bt_hub_control_queue_t control_tx;
    bt_hub_data_queue_t data_tx;
    bt_hub_diagnostics_t diagnostics;
} bt_hub_core_t;

void bt_hub_core_init(bt_hub_core_t *hub,
                      uint8_t hub_id,
                      uint32_t reset_flags_raw,
                      uint16_t reset_cause_compressed,
                      bool watchdog_reset,
                      bool configuration_valid,
                      uint32_t now_ms);

void bt_hub_core_tick(bt_hub_core_t *hub,
                      uint32_t now_ms,
                      uint32_t now_us,
                      bool transport_idle);

bt_hub_result_t bt_hub_core_ingest_can(bt_hub_core_t *hub,
                                        const bt_can_frame_t *frame,
                                        uint32_t receive_local_us,
                                        uint32_t now_ms);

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
                                                bool saturated);

void bt_hub_core_update_port(bt_hub_core_t *hub,
                             uint8_t port_id,
                             bool online,
                             bool initializing,
                             bool stale,
                             const uint8_t accuracy[3],
                             uint32_t reset_attempts,
                             uint32_t parser_errors,
                             uint32_t uart_errors);

void bt_hub_core_note_sensor_event(bt_hub_core_t *hub,
                                   uint8_t event_code,
                                   uint8_t port_id,
                                   uint16_t value,
                                   uint8_t severity,
                                   uint8_t flags);

void bt_hub_core_note_bus_off(bt_hub_core_t *hub, uint32_t now_ms);
void bt_hub_core_note_bus_recovered(bt_hub_core_t *hub, uint32_t now_ms);
void bt_hub_core_set_error_passive(bt_hub_core_t *hub, bool error_passive);
void bt_hub_core_set_configuration_valid(bt_hub_core_t *hub,
                                         bool valid,
                                         uint16_t reason);

bool bt_hub_core_tx_peek(const bt_hub_core_t *hub, bt_can_frame_t *frame);
void bt_hub_core_tx_commit(bt_hub_core_t *hub);
uint16_t bt_hub_core_tx_pending(const bt_hub_core_t *hub);

#ifdef __cplusplus
}
#endif

#endif
