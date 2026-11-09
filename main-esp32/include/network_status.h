#ifndef BREATHTRACK_NETWORK_STATUS_H
#define BREATHTRACK_NETWORK_STATUS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BT_NETWORK_STATUS_TIMEOUT_MS 3000U

typedef struct {
    uint32_t updated_ms;
    bool valid;
    bool wifi_configured;
    bool server_configured;
    bool wifi_connected;
    bool server_connected;
    char ip_address[16];
} bt_network_status_t;

void bt_network_status_validate(bt_network_status_t *status, uint32_t now_ms);
const char *bt_network_wifi_label(const bt_network_status_t *status);
const char *bt_network_server_label(const bt_network_status_t *status);

#ifdef __cplusplus
}
#endif

#endif
