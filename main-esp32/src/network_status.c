#include "network_status.h"

#include <stddef.h>

void bt_network_status_validate(bt_network_status_t *status, uint32_t now_ms)
{
    if (status == NULL) { return; }
    if (!status->valid ||
        ((uint32_t)(now_ms - status->updated_ms) > BT_NETWORK_STATUS_TIMEOUT_MS)) {
        status->valid = false;
        status->wifi_connected = false;
        status->server_connected = false;
    }
    if (!status->wifi_configured) { status->wifi_connected = false; }
    if (!status->wifi_connected || !status->server_configured) {
        status->server_connected = false;
    }
    if (!status->wifi_connected) { status->ip_address[0] = '\0'; }
}

const char *bt_network_wifi_label(const bt_network_status_t *status)
{
    if ((status == NULL) || !status->valid) { return "--"; }
    if (!status->wifi_configured) { return "SETUP"; }
    return status->wifi_connected ? "ON" : "WAIT";
}

const char *bt_network_server_label(const bt_network_status_t *status)
{
    if ((status == NULL) || !status->valid) { return "--"; }
    if (!status->server_configured) { return "SETUP"; }
    if (!status->wifi_connected) { return "WAIT"; }
    return status->server_connected ? "ON" : "OFF";
}
