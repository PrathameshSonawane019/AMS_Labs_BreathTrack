#ifndef BREATHTRACK_STATUS_DISPLAY_H
#define BREATHTRACK_STATUS_DISPLAY_H

#include "live_health.h"
#include "network_status.h"

typedef struct {
    uint32_t rx_frames;
    uint32_t missing_vectors;
    uint32_t tx_errors;
    uint32_t bus_off_events;
    uint32_t application_drops;
} bt_display_link_t;

bool bt_status_display_init(void);
void bt_status_display_publish(const bt_live_health_snapshot_t *snapshot,
                                const bt_display_link_t *link,
                                const bt_network_status_t *network,
                                uint8_t transport_state, uint32_t now_ms);

#endif
