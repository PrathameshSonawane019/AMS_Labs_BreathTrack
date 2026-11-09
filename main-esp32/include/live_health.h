#ifndef BREATHTRACK_LIVE_HEALTH_H
#define BREATHTRACK_LIVE_HEALTH_H

#include "controller_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BT_LIVE_SAMPLE_TIMEOUT_MS 500U
#define BT_LIVE_RECOVERY_NOTICE_MS 5000U
#define BT_LIVE_CHECK_AFTER_MS 10000U
#define BT_LIVE_SENSOR_COUNT (BT_CAN_HUB_COUNT * BT_CAN_PORT_COUNT)

typedef enum {
    BT_LIVE_SENSOR_UNUSED = 0,
    BT_LIVE_SENSOR_HUB_OFF,
    BT_LIVE_SENSOR_OFFLINE,
    BT_LIVE_SENSOR_RECOVERING,
    BT_LIVE_SENSOR_CHECK,
    BT_LIVE_SENSOR_READY,
    BT_LIVE_SENSOR_NO_DATA,
    BT_LIVE_SENSOR_LIVE
} bt_live_sensor_state_t;

typedef struct {
    uint32_t last_reset_ms;
    uint32_t recovery_started_ms;
    uint32_t last_status_ms;
    uint32_t rate_window_ms;
    uint16_t reset_count;
    uint16_t window_samples;
    uint16_t sample_rate;
    uint8_t parser_error_low;
    uint8_t status_flags;
    uint8_t retry_count;
    bool reset_known;
    bool reset_low_only;
    bool reset_event_seen;
    bool status_seen;
    bool recovery_active;
    bool window_started;
    bool rate_known;
} bt_live_sensor_diagnostics_t;

typedef struct {
    uint32_t session_id;
    uint32_t last_sample_ms[BT_CAN_HUB_COUNT * BT_CAN_PORT_COUNT];
    uint16_t seen_mask;
    bt_live_sensor_diagnostics_t sensors[BT_LIVE_SENSOR_COUNT];
} bt_live_health_t;

typedef struct {
    uint8_t hubs_online;
    uint8_t hubs_expected;
    uint8_t sensors_online;
    uint8_t sensors_expected;
    uint8_t sensors_receiving;
    uint8_t sensors_online_per_hub[BT_CAN_HUB_COUNT];
    uint8_t sensors_receiving_per_hub[BT_CAN_HUB_COUNT];
    uint8_t controller_state;
    bool commissioning;
    uint8_t required_hub_mask;
    uint8_t hubs_online_mask;
    uint8_t sensor_state[BT_LIVE_SENSOR_COUNT];
    uint16_t sensor_rate[BT_LIVE_SENSOR_COUNT];
    uint16_t sensor_reset_count[BT_LIVE_SENSOR_COUNT];
    uint8_t sensor_parser_error_low[BT_LIVE_SENSOR_COUNT];
    uint16_t rate_known_mask;
    uint16_t reset_known_mask;
    uint16_t reset_low_only_mask;
    uint16_t parser_known_mask;
} bt_live_health_snapshot_t;

void bt_live_health_init(bt_live_health_t *health);
void bt_live_health_note_sample(bt_live_health_t *health,
                                const bt_sensor_sample_t *sample,
                                uint32_t session_id, uint32_t now_ms);
void bt_live_health_note_event(bt_live_health_t *health, uint8_t hub_id,
                               const bt_can_event_t *event, uint32_t now_ms);
void bt_live_health_note_status(bt_live_health_t *health,
                                const bt_can_frame_t *frame, uint32_t now_ms);
const char *bt_live_sensor_state_name(uint8_t state);
void bt_live_health_snapshot(const bt_live_health_t *health,
                             const bt_main_controller_t *controller,
                             bool can_running, uint32_t now_ms,
                             bt_live_health_snapshot_t *snapshot);

#ifdef __cplusplus
}
#endif

#endif
