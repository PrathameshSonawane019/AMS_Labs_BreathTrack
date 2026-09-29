#ifndef BREATHTRACK_SMOKE_STATUS_H
#define BREATHTRACK_SMOKE_STATUS_H

#include <stdint.h>

#include "breathtrack_can.h"

#ifdef __cplusplus
extern "C" {
#endif
#define BT_HUB_SMOKE_MAGIC 0x42544831UL /* ASCII "BTH1" */
#define BT_HUB_SMOKE_STATUS_VERSION 1U

#define BT_HUB_FAULT_HSE_FALLBACK 0x01U
#define BT_HUB_FAULT_CLOCK_CONFIG 0x02U
#define BT_HUB_FAULT_HEARTBEAT_CODEC 0x04U
#define BT_HUB_FAULT_ID_CHANGED 0x08U

typedef struct {
    uint32_t magic;
    uint16_t status_version;
    uint16_t status_size;
    uint32_t reset_flags_raw;
    uint32_t system_clock_hz;
    uint32_t tick_ms;
    uint32_t loop_count;
    uint16_t heartbeat_can_id;
    uint8_t heartbeat_length;
    uint8_t heartbeat_data[BT_CAN_FRAME_LENGTH];
    uint8_t hse_ready;
    uint8_t hub_id_latched;
    uint8_t hub_id_live;
    uint8_t fault_flags;
} bt_hub_smoke_status_t;

extern volatile bt_hub_smoke_status_t g_bt_hub_smoke_status;

#ifdef __cplusplus
}
#endif

#endif
