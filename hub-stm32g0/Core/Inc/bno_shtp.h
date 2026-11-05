#ifndef BREATHTRACK_BNO_SHTP_H
#define BREATHTRACK_BNO_SHTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BT_BNO_PORT_COUNT 3U
#define BT_BNO_UART_DMA_BUFFER_SIZE 2048U
#define BT_BNO_UART_FRAME_SIZE 640U
#define BT_BNO_SHTP_CARGO_SIZE 512U
#define BT_BNO_CHANNEL_COUNT 8U
#define BT_BNO_HOST_BYTE_GAP_US 100U

#define BT_BNO_REPORT_ACCELEROMETER 0x01U
#define BT_BNO_REPORT_GYROSCOPE_CALIBRATED 0x02U
#define BT_BNO_REPORT_MAGNETIC_FIELD_CALIBRATED 0x03U

typedef enum {
    BT_BNO_KIND_ACCELEROMETER = 0,
    BT_BNO_KIND_GYROSCOPE,
    BT_BNO_KIND_MAGNETOMETER
} bt_bno_kind_t;

typedef enum {
    BT_BNO_WAIT_ADVERTISEMENT = 0,
    BT_BNO_WAIT_READY,
    BT_BNO_NEED_BUFFER_QUERY,
    BT_BNO_WAIT_BUFFER_STATUS,
    BT_BNO_WAIT_FEATURE_RESPONSE,
    BT_BNO_WAIT_REPORTS,
    BT_BNO_ONLINE,
    BT_BNO_BACKOFF
} bt_bno_state_t;

typedef enum {
    BT_BNO_ACTION_GET_ADVERTISEMENT = 0,
    BT_BNO_ACTION_SET_ACCEL,
    BT_BNO_ACTION_VERIFY_ACCEL,
    BT_BNO_ACTION_SET_GYRO,
    BT_BNO_ACTION_VERIFY_GYRO,
    BT_BNO_ACTION_SET_MAG,
    BT_BNO_ACTION_VERIFY_MAG,
    BT_BNO_ACTION_SOFTWARE_RESET
} bt_bno_action_t;

typedef struct {
    uint8_t axis[3];
    int8_t sign[3];
} bt_bno_axis_transform_t;

typedef struct {
    uint8_t kind;
    int16_t x;
    int16_t y;
    int16_t z;
    uint8_t accuracy;
    uint32_t measurement_time_us;
    bool timing_estimated;
    bool saturated;
} bt_bno_measurement_t;

typedef bool (*bt_bno_uart_write_t)(uint8_t port_id,
                                    const uint8_t *bytes,
                                    size_t length,
                                    void *context);
typedef void (*bt_bno_measurement_callback_t)(uint8_t port_id,
                                               const bt_bno_measurement_t *measurement,
                                               void *context);
typedef void (*bt_bno_event_callback_t)(uint8_t port_id,
                                         uint8_t event_code,
                                         uint16_t value,
                                         void *context);

typedef struct {
    uint8_t port_id;
    bt_bno_state_t state;
    bt_bno_action_t action;
    bt_bno_axis_transform_t transform;
    uint8_t uart_frame[BT_BNO_UART_FRAME_SIZE];
    uint16_t uart_frame_length;
    bool uart_in_frame;
    bool uart_escape;
    uint32_t uart_frame_start_us;
    uint8_t cargo[BT_BNO_SHTP_CARGO_SIZE];
    uint16_t cargo_length;
    uint16_t cargo_expected;
    uint8_t cargo_channel;
    uint32_t cargo_reference_time_us;
    bool cargo_active;
    bool channel_seen[BT_BNO_CHANNEL_COUNT];
    uint8_t channel_expected_sequence[BT_BNO_CHANNEL_COUNT];
    uint8_t tx_sequence[BT_BNO_CHANNEL_COUNT];
    uint16_t tx_credit;
    bool advertisement_seen;
    bool report_seen[3];
    uint8_t accuracy[3];
    uint8_t startup_flags;
    uint32_t last_report_ms[3];
    uint32_t last_packet_ms;
    uint32_t state_started_ms;
    uint32_t next_action_ms;
    uint32_t outage_started_ms;
    uint32_t uart_bytes;
    uint32_t packets;
    uint32_t parser_errors;
    uint32_t sequence_errors;
    uint32_t uart_errors;
    uint32_t error_event_bucket;
    uint32_t reset_attempts;
    uint32_t recovery_count;
    uint8_t recovery_stage;
    bool online;
    bool stale;
    bool initializing;
    bt_bno_uart_write_t write_callback;
    bt_bno_measurement_callback_t measurement_callback;
    bt_bno_event_callback_t event_callback;
    void *callback_context;
} bt_bno_port_t;

void bt_bno_port_init(bt_bno_port_t *port,
                      uint8_t port_id,
                      const bt_bno_axis_transform_t *transform,
                      uint32_t now_ms,
                      bt_bno_uart_write_t write_callback,
                      bt_bno_measurement_callback_t measurement_callback,
                      bt_bno_event_callback_t event_callback,
                      void *callback_context);

void bt_bno_port_feed(bt_bno_port_t *port,
                      const uint8_t *bytes,
                      size_t length,
                      uint32_t arrival_time_us,
                      uint32_t now_ms);

void bt_bno_port_tick(bt_bno_port_t *port,
                      uint32_t now_ms,
                      bool configuration_allowed);

/* Sends the executable reset without waiting for UART buffer credit. This is
 * used only for startup/recovery when a silent BNO085 cannot answer a buffer
 * status query. */
bool bt_bno_port_request_software_reset(bt_bno_port_t *port,
                                        uint32_t now_ms);
void bt_bno_port_note_uart_error(bt_bno_port_t *port);
bool bt_bno_port_configuration_complete(const bt_bno_port_t *port);
bool bt_bno_axis_transform_valid(const bt_bno_axis_transform_t *transform);

/* Exposed for deterministic host tests and documented fixed-point conversion. */
int16_t bt_bno_accel_q8_to_mg(int16_t value, bool *saturated);
int16_t bt_bno_gyro_q9_to_cdeg_s(int16_t value, bool *saturated);
int16_t bt_bno_mag_q4_to_dut(int16_t value, bool *saturated);

#ifdef __cplusplus
}
#endif

#endif
