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
    BT_MAIN_TWAI_RECOVERY_FAILED = 7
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
} bt_main_status_t;

extern volatile bt_main_status_t g_bt_main_status;

#endif
