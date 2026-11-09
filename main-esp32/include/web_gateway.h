#ifndef BREATHTRACK_WEB_GATEWAY_H
#define BREATHTRACK_WEB_GATEWAY_H

#include <stdbool.h>
#include <stdint.h>

#include "breathtrack_types.h"
#include "network_status.h"

typedef enum {
    BT_WEB_COMMAND_NONE = 0,
    BT_WEB_COMMAND_START,
    BT_WEB_COMMAND_STOP
} bt_web_command_kind_t;

typedef struct {
    bt_web_command_kind_t kind;
    bool allow_degraded;
} bt_web_command_t;

bool bt_web_gateway_init(void);
bool bt_web_gateway_network_snapshot(bt_network_status_t *status);
bool bt_web_gateway_configure_wifi(const char *ssid, const char *password);
bool bt_web_gateway_configure_server(const char *host, uint16_t port);
void bt_web_gateway_print_configuration(void);
bool bt_web_gateway_publish_sample(const bt_sensor_sample_t *sample,
                                   uint32_t session_id);
bool bt_web_gateway_take_command(bt_web_command_t *command);
void bt_web_gateway_report_command_result(bt_web_command_kind_t command,
                                          const char *result,
                                          uint32_t session_id);
void bt_web_gateway_publish_status(uint8_t controller_state,
                                   uint8_t required_hub_mask,
                                   uint8_t online_hub_mask,
                                   uint8_t configuration_valid_hub_mask,
                                   uint8_t sensors_online,
                                   uint32_t session_id);

#endif
