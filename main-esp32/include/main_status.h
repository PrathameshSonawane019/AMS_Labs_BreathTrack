#ifndef BREATHTRACK_MAIN_STATUS_H
#define BREATHTRACK_MAIN_STATUS_H

#include <stdint.h>

#define BT_MAIN_STATUS_MAGIC 0x42544D31u /* BTM1 */

typedef enum : uint8_t {
    BT_MAIN_BOOTING = 0,
    BT_MAIN_PINS_NOT_VERIFIED = 1,
    BT_MAIN_TWAI_RUNNING = 2,
    BT_MAIN_TWAI_INSTALL_FAILED = 3,
    BT_MAIN_TWAI_START_FAILED = 4,
    BT_MAIN_TASK_CREATE_FAILED = 5,
    BT_MAIN_TWAI_RECOVERING = 6,
    BT_MAIN_TWAI_RECOVERY_FAILED = 7,
    BT_MAIN_CODEC_FAILED = 8,
    BT_MAIN_RX_QUEUE_CREATE_FAILED = 9
} bt_main_state_t;

typedef struct {
    uint32_t magic;
    uint8_t protocol_version;
    uint8_t codec_self_test_ok;
    uint8_t pins_verified;
    volatile uint8_t state;
    volatile uint32_t rx_total;
    volatile uint32_t rx_known_id;
    volatile uint32_t rx_invalid_format;
    volatile uint32_t rx_unknown_id;
    volatile uint32_t rx_driver_errors;
    volatile uint32_t rx_queue_full_alerts;
    volatile uint32_t error_passive_alerts;
    volatile uint32_t bus_off_events;
    volatile uint32_t bus_recovered_events;
    volatile uint32_t last_can_id;
    volatile uint32_t tx_total;
    volatile uint32_t tx_errors;
    volatile uint32_t rx_app_queue_full;
    volatile uint32_t samples_emitted;
    volatile uint32_t events_received;
    volatile uint32_t last_session_id;
    volatile uint16_t last_sample_counter;
    volatile uint8_t last_sample_sensor;
    volatile uint8_t controller_state;
    volatile uint8_t hubs_online_mask;
    volatile uint8_t hubs_configuration_valid_mask;
    volatile uint8_t sensors_online;
    volatile uint32_t web_samples_queued;
    volatile uint32_t web_samples_sent;
    volatile uint32_t web_sample_queue_drops;
    volatile uint32_t web_batches_sent;
    volatile uint32_t web_send_failures;
    volatile uint8_t sensors_receiving;
    volatile uint8_t display_ready;
    volatile uint32_t display_updates;
    volatile uint32_t display_errors;
    volatile uint8_t display_page;
    volatile uint32_t display_rx_rate;
} bt_main_status_t;

extern volatile bt_main_status_t g_bt_main_status;

#endif
