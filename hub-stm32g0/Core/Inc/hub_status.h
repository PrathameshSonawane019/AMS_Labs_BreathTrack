#ifndef BREATHTRACK_HUB_STATUS_H
#define BREATHTRACK_HUB_STATUS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BT_HUB_STATUS_MAGIC 0x42544832UL /* ASCII "BTH2" */
#define BT_HUB_STATUS_VERSION 3U

#define BT_HUB_I2C_PROBE_NOT_RUN 0x00U
#define BT_HUB_I2C_PROBE_BUS_STUCK 0xFEU
#define BT_HUB_I2C_PROBE_NO_ACK 0xFFU

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    uint32_t reset_flags_raw;
    uint32_t system_clock_hz;
    uint32_t loop_count;
    uint32_t can_rx_frames;
    uint32_t can_tx_pending;
    uint32_t can_bus_off_count;
    uint32_t sensor_packets[3];
    uint32_t sensor_parser_errors[3];
    uint8_t hub_id_latched;
    uint8_t hub_id_live;
    uint8_t hub_state;
    uint8_t sensor_online_mask;
    uint8_t configuration_valid;
    uint8_t clock_valid;
    uint8_t transport_valid;
    uint8_t watchdog_enabled;
    /* Temporary cold-start diagnostic. An address value (0x28/0x29 or
     * 0x4A/0x4B) is the first I2C address that acknowledged. */
    uint8_t sensor_i2c_probe[3];
    uint8_t sensor_i2c_probe_done_mask;
} bt_hub_status_t;

extern volatile bt_hub_status_t g_bt_hub_status;

#ifdef __cplusplus
}
#endif

#endif
