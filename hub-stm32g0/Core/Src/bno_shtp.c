#include "bno_shtp.h"

#include <limits.h>
#include <string.h>

#include "breathtrack_can.h"

#define BT_BNO_UART_FLAG 0x7EU
#define BT_BNO_UART_ESCAPE 0x7DU
#define BT_BNO_UART_ESCAPE_XOR 0x20U
#define BT_BNO_UART_PROTOCOL_CONTROL 0x00U
#define BT_BNO_UART_PROTOCOL_SHTP 0x01U

#define BT_BNO_CHANNEL_COMMAND 0U
#define BT_BNO_CHANNEL_EXECUTABLE 1U
#define BT_BNO_CHANNEL_CONTROL 2U
#define BT_BNO_CHANNEL_INPUT_NORMAL 3U

#define BT_BNO_REPORT_ADVERTISEMENT 0x00U
#define BT_BNO_REPORT_BASE_TIMESTAMP 0xFBU
#define BT_BNO_REPORT_COMMAND_RESPONSE 0xF1U
#define BT_BNO_REPORT_SET_FEATURE 0xFDU
#define BT_BNO_REPORT_GET_FEATURE 0xFEU
#define BT_BNO_REPORT_GET_FEATURE_RESPONSE 0xFCU
#define BT_BNO_EXECUTABLE_RESET 0x01U
#define BT_BNO_COMMAND_INITIALIZE 0x04U
#define BT_BNO_COMMAND_UNSOLICITED 0x80U
#define BT_BNO_INITIALIZE_SYSTEM 0x01U

#define BT_BNO_STARTUP_RESET_COMPLETE 0x01U
#define BT_BNO_STARTUP_SH2_INITIALIZED 0x02U
#define BT_BNO_STARTUP_ACCEL_VERIFIED 0x04U
#define BT_BNO_STARTUP_GYRO_VERIFIED 0x08U
#define BT_BNO_STARTUP_MAG_VERIFIED 0x10U
#define BT_BNO_STARTUP_READY_MASK \
    (BT_BNO_STARTUP_RESET_COMPLETE | BT_BNO_STARTUP_SH2_INITIALIZED)
#define BT_BNO_STARTUP_FEATURES_MASK \
    (BT_BNO_STARTUP_ACCEL_VERIFIED | BT_BNO_STARTUP_GYRO_VERIFIED | \
     BT_BNO_STARTUP_MAG_VERIFIED)

#define BT_BNO_ACCEL_INTERVAL_US 10000UL
#define BT_BNO_GYRO_INTERVAL_US 10000UL
#define BT_BNO_MAG_INTERVAL_US 20000UL
#define BT_BNO_INITIAL_REPORT_TIMEOUT_MS 1000UL
#define BT_BNO_PACKET_TIMEOUT_MS 200UL
#define BT_BNO_QUERY_TIMEOUT_MS 100UL
#define BT_BNO_READY_TIMEOUT_MS 1000UL
#define BT_BNO_FEATURE_RESPONSE_TIMEOUT_MS 250UL
#define BT_BNO_ADVERTISEMENT_TIMEOUT_MS 500UL
#define BT_BNO_FIRST_RECOVERY_DELAY_MS 100UL
#define BT_BNO_RESET_RECOVERY_DELAY_MS 500UL
#define BT_BNO_PARSER_EVENT_THRESHOLD 32UL

static uint16_t bt_read_u16(const uint8_t *bytes)
{
    return (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U));
}

static int16_t bt_read_i16(const uint8_t *bytes)
{
    return (int16_t)bt_read_u16(bytes);
}

static int32_t bt_read_i32(const uint8_t *bytes)
{
    const uint32_t value = (uint32_t)bytes[0] |
                           ((uint32_t)bytes[1] << 8U) |
                           ((uint32_t)bytes[2] << 16U) |
                           ((uint32_t)bytes[3] << 24U);
    return (int32_t)value;
}

static uint32_t bt_read_u32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void bt_write_u16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static void bt_write_u32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static int64_t bt_round_divide(int64_t numerator, int64_t denominator)
{
    if (numerator >= 0) {
        return (numerator + denominator / 2) / denominator;
    }
    return -(((-numerator) + denominator / 2) / denominator);
}

static int16_t bt_clamp_i16(int64_t value, bool *saturated)
{
    if (value > INT16_MAX) {
        if (saturated != NULL) {
            *saturated = true;
        }
        return INT16_MAX;
    }
    if (value < INT16_MIN) {
        if (saturated != NULL) {
            *saturated = true;
        }
        return INT16_MIN;
    }
    return (int16_t)value;
}

bool bt_bno_axis_transform_valid(const bt_bno_axis_transform_t *transform)
{
    int8_t permutation_sign;
    int8_t determinant;

    if ((transform == NULL) ||
        (transform->axis[0] > 2U) || (transform->axis[1] > 2U) ||
        (transform->axis[2] > 2U) ||
        (transform->axis[0] == transform->axis[1]) ||
        (transform->axis[0] == transform->axis[2]) ||
        (transform->axis[1] == transform->axis[2]) ||
        ((transform->sign[0] != 1) && (transform->sign[0] != -1)) ||
        ((transform->sign[1] != 1) && (transform->sign[1] != -1)) ||
        ((transform->sign[2] != 1) && (transform->sign[2] != -1))) {
        return false;
    }
    permutation_sign =
        (((transform->axis[0] == 0U) && (transform->axis[1] == 1U)) ||
         ((transform->axis[0] == 1U) && (transform->axis[1] == 2U)) ||
         ((transform->axis[0] == 2U) && (transform->axis[1] == 0U)))
            ? 1
            : -1;
    determinant = (int8_t)(permutation_sign * transform->sign[0] *
                           transform->sign[1] * transform->sign[2]);
    return determinant == 1;
}

int16_t bt_bno_accel_q8_to_mg(int16_t value, bool *saturated)
{
    if (saturated != NULL) {
        *saturated = false;
    }
    return bt_clamp_i16(bt_round_divide((int64_t)value * 10000000LL,
                                        25105024LL), saturated);
}

int16_t bt_bno_gyro_q9_to_cdeg_s(int16_t value, bool *saturated)
{
    if (saturated != NULL) {
        *saturated = false;
    }
    return bt_clamp_i16(bt_round_divide((int64_t)value * 572957795LL,
                                        51200000LL), saturated);
}

int16_t bt_bno_mag_q4_to_dut(int16_t value, bool *saturated)
{
    if (saturated != NULL) {
        *saturated = false;
    }
    return bt_clamp_i16(bt_round_divide((int64_t)value * 5LL, 8LL), saturated);
}

static void bt_bno_parser_error(bt_bno_port_t *port)
{
    uint32_t combined;
    uint32_t bucket;

    ++port->parser_errors;
    combined = port->parser_errors + port->uart_errors;
    bucket = combined / BT_BNO_PARSER_EVENT_THRESHOLD;
    if ((port->event_callback != NULL) &&
        (bucket > port->error_event_bucket)) {
        port->error_event_bucket = bucket;
        port->event_callback(port->port_id,
                             BT_CAN_EVENT_UART_PARSER_THRESHOLD,
                             (uint16_t)combined,
                             port->callback_context);
    }
}

static uint32_t bt_bno_report_time(uint32_t reference_time_us,
                                   int32_t timebase,
                                   uint16_t report_delay)
{
    const int64_t reconstructed = (int64_t)(uint64_t)reference_time_us -
                                  (int64_t)timebase * 100LL +
                                  (int64_t)report_delay * 100LL;
    return (uint32_t)reconstructed;
}

static void bt_bno_apply_transform(const bt_bno_axis_transform_t *transform,
                                   const int16_t input[3],
                                   int16_t output[3],
                                   bool *saturated)
{
    uint8_t index;

    for (index = 0U; index < 3U; ++index) {
        int32_t value = input[transform->axis[index]];

        if (transform->sign[index] < 0) {
            value = -value;
        }
        if (value > INT16_MAX) {
            value = INT16_MAX;
            *saturated = true;
        } else if (value < INT16_MIN) {
            value = INT16_MIN;
            *saturated = true;
        }
        output[index] = (int16_t)value;
    }
}

static bool bt_bno_report_descriptor(uint8_t report_id,
                                     uint8_t *kind,
                                     uint8_t *length)
{
    *length = 10U;
    if (report_id == BT_BNO_REPORT_ACCELEROMETER) {
        *kind = BT_BNO_KIND_ACCELEROMETER;
        return true;
    }
    if (report_id == BT_BNO_REPORT_GYROSCOPE_CALIBRATED) {
        *kind = BT_BNO_KIND_GYROSCOPE;
        return true;
    }
    if (report_id == BT_BNO_REPORT_MAGNETIC_FIELD_CALIBRATED) {
        *kind = BT_BNO_KIND_MAGNETOMETER;
        return true;
    }
    return false;
}

static bool bt_bno_feature_descriptor(uint8_t report_id,
                                      uint8_t *verified_flag)
{
    if (report_id == BT_BNO_REPORT_ACCELEROMETER) {
        *verified_flag = BT_BNO_STARTUP_ACCEL_VERIFIED;
        return true;
    }
    if (report_id == BT_BNO_REPORT_GYROSCOPE_CALIBRATED) {
        *verified_flag = BT_BNO_STARTUP_GYRO_VERIFIED;
        return true;
    }
    if (report_id == BT_BNO_REPORT_MAGNETIC_FIELD_CALIBRATED) {
        *verified_flag = BT_BNO_STARTUP_MAG_VERIFIED;
        return true;
    }
    return false;
}

static void bt_bno_decode_input(bt_bno_port_t *port,
                                const uint8_t *cargo,
                                uint16_t length,
                                uint32_t reference_time_us,
                                uint32_t now_ms)
{
    int32_t timebase;
    uint16_t offset;

    if ((length < 5U) || (cargo[0] != BT_BNO_REPORT_BASE_TIMESTAMP)) {
        bt_bno_parser_error(port);
        return;
    }
    timebase = bt_read_i32(&cargo[1]);
    offset = 5U;
    while (offset < length) {
        bt_bno_measurement_t measurement = {0};
        uint8_t report_length = 0U;
        int16_t raw[3];
        int16_t converted[3];
        int16_t transformed[3];
        uint16_t report_delay;
        uint8_t axis;
        bool saturated = false;

        if (!bt_bno_report_descriptor(cargo[offset], &measurement.kind,
                                      &report_length)) {
            bt_bno_parser_error(port);
            return;
        }
        if ((uint16_t)(length - offset) < report_length) {
            bt_bno_parser_error(port);
            return;
        }

        report_delay = (uint16_t)(((uint16_t)(cargo[offset + 2U] & 0xFCU) << 6U) |
                                  cargo[offset + 3U]);
        measurement.accuracy = (uint8_t)(cargo[offset + 2U] & 0x03U);
        measurement.measurement_time_us =
            bt_bno_report_time(reference_time_us, timebase, report_delay);
        measurement.timing_estimated = true;
        for (axis = 0U; axis < 3U; ++axis) {
            bool axis_saturated = false;

            raw[axis] = bt_read_i16(&cargo[offset + 4U + (uint16_t)axis * 2U]);
            if (measurement.kind == BT_BNO_KIND_ACCELEROMETER) {
                converted[axis] = bt_bno_accel_q8_to_mg(raw[axis],
                                                        &axis_saturated);
            } else if (measurement.kind == BT_BNO_KIND_GYROSCOPE) {
                converted[axis] = bt_bno_gyro_q9_to_cdeg_s(raw[axis],
                                                            &axis_saturated);
            } else {
                converted[axis] = bt_bno_mag_q4_to_dut(raw[axis],
                                                       &axis_saturated);
            }
            saturated = saturated || axis_saturated;
        }
        bt_bno_apply_transform(&port->transform, converted, transformed,
                               &saturated);
        measurement.x = transformed[0];
        measurement.y = transformed[1];
        measurement.z = transformed[2];
        measurement.saturated = saturated;

        port->report_seen[measurement.kind] = true;
        port->accuracy[measurement.kind] = measurement.accuracy;
        port->last_report_ms[measurement.kind] = now_ms;
        port->last_packet_ms = now_ms;
        if (port->measurement_callback != NULL) {
            port->measurement_callback(port->port_id, &measurement,
                                       port->callback_context);
        }
        offset = (uint16_t)(offset + report_length);
    }
}

static void bt_bno_process_control(bt_bno_port_t *port,
                                   const uint8_t *cargo,
                                   uint16_t length)
{
    uint16_t offset = 0U;

    while (offset < length) {
        const uint16_t remaining = (uint16_t)(length - offset);
        const uint8_t report_id = cargo[offset];

        if (report_id == BT_BNO_REPORT_COMMAND_RESPONSE) {
            if (remaining < 16U) {
                bt_bno_parser_error(port);
                return;
            }
            if ((cargo[offset + 2U] ==
                 (BT_BNO_COMMAND_INITIALIZE | BT_BNO_COMMAND_UNSOLICITED)) &&
                (cargo[offset + 6U] == BT_BNO_INITIALIZE_SYSTEM)) {
                port->startup_flags |= BT_BNO_STARTUP_SH2_INITIALIZED;
            }
            offset = (uint16_t)(offset + 16U);
        } else if (report_id == BT_BNO_REPORT_GET_FEATURE_RESPONSE) {
            uint8_t verified_flag;
            uint32_t reported_interval_us;

            if (remaining < 17U) {
                bt_bno_parser_error(port);
                return;
            }
            if (bt_bno_feature_descriptor(cargo[offset + 1U],
                                          &verified_flag)) {
                reported_interval_us = bt_read_u32(&cargo[offset + 5U]);
                /* SH-2 may quantize the requested period to the sensor's
                 * supported base interval. A matching response with a
                 * non-zero period proves that the feature is enabled; live
                 * report freshness below verifies the resulting cadence. */
                if (reported_interval_us != 0U) {
                    port->startup_flags |= verified_flag;
                } else {
                    port->startup_flags &= (uint8_t)~verified_flag;
                }
            }
            offset = (uint16_t)(offset + 17U);
        } else {
            /* Other valid SH-2 control reports are not needed for bring-up. */
            return;
        }
    }
}

static void bt_bno_process_cargo(bt_bno_port_t *port,
                                  uint8_t channel,
                                  const uint8_t *cargo,
                                  uint16_t length,
                                  uint32_t reference_time_us,
                                  uint32_t now_ms)
{
    if ((channel == BT_BNO_CHANNEL_COMMAND) && (length > 0U) &&
        (cargo[0] == BT_BNO_REPORT_ADVERTISEMENT)) {
        if ((port->state == BT_BNO_ONLINE) ||
            (port->state == BT_BNO_WAIT_REPORTS)) {
            if (!port->stale && (port->event_callback != NULL)) {
                port->event_callback(port->port_id,
                                     BT_CAN_EVENT_SENSOR_TIMEOUT, 1U,
                                     port->callback_context);
            }
            port->outage_started_ms = now_ms;
            port->online = false;
            port->stale = true;
            port->initializing = true;
            memset(port->report_seen, 0, sizeof(port->report_seen));
        }
        port->startup_flags = 0U;
        port->advertisement_seen = true;
        port->state = BT_BNO_WAIT_READY;
        port->state_started_ms = now_ms;
        port->last_packet_ms = now_ms;
    } else if ((channel == BT_BNO_CHANNEL_EXECUTABLE) &&
               (length == 1U) &&
               (cargo[0] == BT_BNO_EXECUTABLE_RESET)) {
        port->startup_flags |= BT_BNO_STARTUP_RESET_COMPLETE;
    } else if (channel == BT_BNO_CHANNEL_CONTROL) {
        bt_bno_process_control(port, cargo, length);
    } else if (channel == BT_BNO_CHANNEL_INPUT_NORMAL) {
        bt_bno_decode_input(port, cargo, length, reference_time_us, now_ms);
    }
}

static void bt_bno_process_shtp(bt_bno_port_t *port,
                                const uint8_t *transfer,
                                uint16_t transfer_length,
                                uint32_t reference_time_us,
                                uint32_t now_ms)
{
    uint16_t declared;
    uint8_t channel;
    uint8_t sequence;
    bool continuation;
    bool sequence_valid = true;
    uint16_t fragment_length;

    if (transfer_length < 4U) {
        bt_bno_parser_error(port);
        return;
    }
    declared = bt_read_u16(transfer);
    continuation = (declared & 0x8000U) != 0U;
    declared &= 0x7FFFU;
    channel = transfer[2];
    sequence = transfer[3];
    if ((declared < transfer_length) || (declared < 4U) ||
        (declared > (BT_BNO_SHTP_CARGO_SIZE + 4U)) ||
        (channel >= BT_BNO_CHANNEL_COUNT)) {
        bt_bno_parser_error(port);
        return;
    }
    if (!continuation && (channel == BT_BNO_CHANNEL_COMMAND) &&
        (transfer_length > 4U) &&
        (transfer[4] == BT_BNO_REPORT_ADVERTISEMENT)) {
        memset(port->channel_seen, 0, sizeof(port->channel_seen));
        port->cargo_active = false;
    }
    if (port->channel_seen[channel] &&
        (sequence != port->channel_expected_sequence[channel])) {
        ++port->sequence_errors;
        bt_bno_parser_error(port);
        sequence_valid = false;
    }
    port->channel_seen[channel] = true;
    port->channel_expected_sequence[channel] = (uint8_t)(sequence + 1U);
    ++port->packets;
    port->last_packet_ms = now_ms;
    fragment_length = (uint16_t)(transfer_length - 4U);

    if (continuation) {
        const uint16_t remaining = (uint16_t)(port->cargo_expected -
                                               port->cargo_length);

        if (!sequence_valid || !port->cargo_active ||
            (port->cargo_channel != channel) ||
            ((uint16_t)(declared - 4U) != remaining) ||
            (fragment_length > remaining)) {
            port->cargo_active = false;
            bt_bno_parser_error(port);
            return;
        }
        memcpy(&port->cargo[port->cargo_length], &transfer[4], fragment_length);
        port->cargo_length = (uint16_t)(port->cargo_length + fragment_length);
        if (port->cargo_length == port->cargo_expected) {
            bt_bno_process_cargo(port, channel, port->cargo,
                                 port->cargo_length,
                                 port->cargo_reference_time_us, now_ms);
            port->cargo_active = false;
        }
        return;
    }

    if (port->cargo_active) {
        port->cargo_active = false;
        bt_bno_parser_error(port);
    }
    if (!sequence_valid) {
        return;
    }
    if (declared == transfer_length) {
        bt_bno_process_cargo(port, channel, &transfer[4], fragment_length,
                             reference_time_us, now_ms);
    } else {
        memcpy(port->cargo, &transfer[4], fragment_length);
        port->cargo_length = fragment_length;
        port->cargo_expected = (uint16_t)(declared - 4U);
        port->cargo_channel = channel;
        port->cargo_reference_time_us = reference_time_us;
        port->cargo_active = true;
    }
}

static void bt_bno_process_uart_frame(bt_bno_port_t *port,
                                      uint32_t reference_time_us,
                                      uint32_t now_ms)
{
    const uint8_t protocol = port->uart_frame[0];

    if (protocol == BT_BNO_UART_PROTOCOL_CONTROL) {
        if (port->uart_frame_length == 3U) {
            port->tx_credit = bt_read_u16(&port->uart_frame[1]);
            port->last_packet_ms = now_ms;
        } else if (port->uart_frame_length != 1U) {
            bt_bno_parser_error(port);
        }
        return;
    }
    if (protocol != BT_BNO_UART_PROTOCOL_SHTP) {
        bt_bno_parser_error(port);
        return;
    }
    bt_bno_process_shtp(port, &port->uart_frame[1],
                        (uint16_t)(port->uart_frame_length - 1U),
                        reference_time_us, now_ms);
}

void bt_bno_port_init(bt_bno_port_t *port,
                      uint8_t port_id,
                      const bt_bno_axis_transform_t *transform,
                      uint32_t now_ms,
                      bt_bno_uart_write_t write_callback,
                      bt_bno_measurement_callback_t measurement_callback,
                      bt_bno_event_callback_t event_callback,
                      void *callback_context)
{
    static const bt_bno_axis_transform_t identity = {{0U, 1U, 2U},
                                                      {1, 1, 1}};

    if (port == NULL) {
        return;
    }
    memset(port, 0, sizeof(*port));
    port->port_id = port_id;
    port->state = BT_BNO_WAIT_ADVERTISEMENT;
    port->action = BT_BNO_ACTION_GET_ADVERTISEMENT;
    port->transform = bt_bno_axis_transform_valid(transform)
                          ? *transform
                          : identity;
    port->state_started_ms = now_ms;
    port->last_packet_ms = now_ms;
    port->initializing = true;
    port->write_callback = write_callback;
    port->measurement_callback = measurement_callback;
    port->event_callback = event_callback;
    port->callback_context = callback_context;
}

void bt_bno_port_feed(bt_bno_port_t *port,
                      const uint8_t *bytes,
                      size_t length,
                      uint32_t arrival_time_us,
                      uint32_t now_ms)
{
    size_t index;

    if ((port == NULL) || ((bytes == NULL) && (length != 0U))) {
        return;
    }
    port->uart_bytes += (uint32_t)length;
    for (index = 0U; index < length; ++index) {
        uint8_t value = bytes[index];
        const uint32_t bytes_after = (uint32_t)(length - index - 1U);
        const uint32_t byte_time_us = arrival_time_us -
                                      (bytes_after * 10U) / 3U;

        if (value == BT_BNO_UART_FLAG) {
            if (port->uart_in_frame && (port->uart_frame_length > 0U)) {
                bt_bno_process_uart_frame(port, port->uart_frame_start_us,
                                          now_ms);
            }
            port->uart_in_frame = true;
            port->uart_escape = false;
            port->uart_frame_length = 0U;
            port->uart_frame_start_us = byte_time_us;
            continue;
        }
        if (!port->uart_in_frame) {
            continue;
        }
        if (port->uart_escape) {
            value ^= BT_BNO_UART_ESCAPE_XOR;
            port->uart_escape = false;
        } else if (value == BT_BNO_UART_ESCAPE) {
            port->uart_escape = true;
            continue;
        }
        if (port->uart_frame_length >= BT_BNO_UART_FRAME_SIZE) {
            port->uart_in_frame = false;
            port->uart_escape = false;
            port->uart_frame_length = 0U;
            bt_bno_parser_error(port);
            continue;
        }
        port->uart_frame[port->uart_frame_length++] = value;
    }
}

static bool bt_bno_write_framed(bt_bno_port_t *port,
                                const uint8_t *payload,
                                uint16_t length)
{
    uint8_t framed[96];
    uint16_t input;
    uint16_t output = 0U;

    if ((port->write_callback == NULL) ||
        (((uint32_t)length * 2U + 2U) > sizeof(framed))) {
        return false;
    }
    framed[output++] = BT_BNO_UART_FLAG;
    for (input = 0U; input < length; ++input) {
        if ((payload[input] == BT_BNO_UART_FLAG) ||
            (payload[input] == BT_BNO_UART_ESCAPE)) {
            framed[output++] = BT_BNO_UART_ESCAPE;
            framed[output++] = (uint8_t)(payload[input] ^ BT_BNO_UART_ESCAPE_XOR);
        } else {
            framed[output++] = payload[input];
        }
    }
    framed[output++] = BT_BNO_UART_FLAG;
    return port->write_callback(port->port_id, framed, output,
                                port->callback_context);
}

static uint16_t bt_bno_framed_length(const uint8_t *payload, uint16_t length)
{
    uint16_t framed_length = 2U;
    uint16_t index;

    for (index = 0U; index < length; ++index) {
        framed_length = (uint16_t)(framed_length +
            (((payload[index] == BT_BNO_UART_FLAG) ||
              (payload[index] == BT_BNO_UART_ESCAPE)) ? 2U : 1U));
    }
    return framed_length;
}

static bool bt_bno_send_buffer_query(bt_bno_port_t *port)
{
    const uint8_t query[1] = {BT_BNO_UART_PROTOCOL_CONTROL};

    port->tx_credit = 0U;
    return bt_bno_write_framed(port, query, sizeof(query));
}

static bool bt_bno_send_shtp(bt_bno_port_t *port,
                             uint8_t channel,
                             const uint8_t *cargo,
                             uint16_t cargo_length)
{
    uint8_t transfer[32];
    const uint16_t shtp_length = (uint16_t)(cargo_length + 4U);

    if ((channel >= BT_BNO_CHANNEL_COUNT) ||
        ((uint32_t)shtp_length + 1U > sizeof(transfer))) {
        return false;
    }
    transfer[0] = BT_BNO_UART_PROTOCOL_SHTP;
    bt_write_u16(&transfer[1], shtp_length);
    transfer[3] = channel;
    transfer[4] = port->tx_sequence[channel]++;
    memcpy(&transfer[5], cargo, cargo_length);
    if (bt_bno_framed_length(transfer, (uint16_t)(shtp_length + 1U)) >
        port->tx_credit) {
        --port->tx_sequence[channel];
        return false;
    }
    if (!bt_bno_write_framed(port, transfer, (uint16_t)(shtp_length + 1U))) {
        return false;
    }
    port->tx_credit = 0U;
    return true;
}

bool bt_bno_port_request_software_reset(bt_bno_port_t *port,
                                        uint32_t now_ms)
{
    uint8_t transfer[6];

    if (port == NULL) {
        return false;
    }
    transfer[0] = BT_BNO_UART_PROTOCOL_SHTP;
    bt_write_u16(&transfer[1], 5U);
    transfer[3] = BT_BNO_CHANNEL_EXECUTABLE;
    transfer[4] = port->tx_sequence[BT_BNO_CHANNEL_EXECUTABLE]++;
    transfer[5] = BT_BNO_EXECUTABLE_RESET;
    if (!bt_bno_write_framed(port, transfer, sizeof(transfer))) {
        --port->tx_sequence[BT_BNO_CHANNEL_EXECUTABLE];
        return false;
    }

    ++port->reset_attempts;
    memset(port->report_seen, 0, sizeof(port->report_seen));
    memset(port->channel_seen, 0, sizeof(port->channel_seen));
    memset(port->channel_expected_sequence, 0,
           sizeof(port->channel_expected_sequence));
    memset(port->tx_sequence, 0, sizeof(port->tx_sequence));
    port->cargo_active = false;
    port->tx_credit = 0U;
    port->advertisement_seen = false;
    port->startup_flags = 0U;
    port->state = BT_BNO_WAIT_ADVERTISEMENT;
    port->action = BT_BNO_ACTION_GET_ADVERTISEMENT;
    port->state_started_ms = now_ms;
    port->last_packet_ms = now_ms;
    if (port->event_callback != NULL) {
        port->event_callback(port->port_id,
                             BT_CAN_EVENT_SENSOR_RESET_ATTEMPTED,
                             (uint16_t)port->reset_attempts,
                             port->callback_context);
    }
    return true;
}

static bool bt_bno_send_feature(bt_bno_port_t *port,
                                uint8_t report_id,
                                uint32_t interval_us)
{
    uint8_t payload[17] = {0};

    payload[0] = BT_BNO_REPORT_SET_FEATURE;
    payload[1] = report_id;
    bt_write_u32(&payload[5], interval_us);
    return bt_bno_send_shtp(port, BT_BNO_CHANNEL_CONTROL,
                            payload, sizeof(payload));
}

static bool bt_bno_send_get_feature(bt_bno_port_t *port, uint8_t report_id)
{
    const uint8_t payload[2] = {BT_BNO_REPORT_GET_FEATURE, report_id};

    return bt_bno_send_shtp(port, BT_BNO_CHANNEL_CONTROL,
                            payload, sizeof(payload));
}

static bool bt_bno_perform_action(bt_bno_port_t *port, uint32_t now_ms)
{
    bool sent = false;

    switch (port->action) {
        case BT_BNO_ACTION_GET_ADVERTISEMENT: {
            const uint8_t request[2] = {BT_BNO_REPORT_ADVERTISEMENT, 1U};
            sent = bt_bno_send_shtp(port, BT_BNO_CHANNEL_COMMAND,
                                    request, sizeof(request));
            if (sent) {
                port->state = BT_BNO_WAIT_ADVERTISEMENT;
                port->advertisement_seen = false;
            }
            break;
        }
        case BT_BNO_ACTION_SET_ACCEL:
            sent = bt_bno_send_feature(port, BT_BNO_REPORT_ACCELEROMETER,
                                       BT_BNO_ACCEL_INTERVAL_US);
            if (sent) {
                port->startup_flags &= (uint8_t)(
                    UINT8_MAX ^ BT_BNO_STARTUP_ACCEL_VERIFIED);
                port->action = BT_BNO_ACTION_VERIFY_ACCEL;
                port->state = BT_BNO_NEED_BUFFER_QUERY;
                port->next_action_ms = now_ms + 10U;
            }
            break;
        case BT_BNO_ACTION_VERIFY_ACCEL:
            sent = bt_bno_send_get_feature(port,
                                           BT_BNO_REPORT_ACCELEROMETER);
            if (sent) {
                port->state = BT_BNO_WAIT_FEATURE_RESPONSE;
            }
            break;
        case BT_BNO_ACTION_SET_GYRO:
            sent = bt_bno_send_feature(port,
                                       BT_BNO_REPORT_GYROSCOPE_CALIBRATED,
                                       BT_BNO_GYRO_INTERVAL_US);
            if (sent) {
                port->startup_flags &= (uint8_t)(
                    UINT8_MAX ^ BT_BNO_STARTUP_GYRO_VERIFIED);
                port->action = BT_BNO_ACTION_VERIFY_GYRO;
                port->state = BT_BNO_NEED_BUFFER_QUERY;
                port->next_action_ms = now_ms + 10U;
            }
            break;
        case BT_BNO_ACTION_VERIFY_GYRO:
            sent = bt_bno_send_get_feature(
                port, BT_BNO_REPORT_GYROSCOPE_CALIBRATED);
            if (sent) {
                port->state = BT_BNO_WAIT_FEATURE_RESPONSE;
            }
            break;
        case BT_BNO_ACTION_SET_MAG:
            sent = bt_bno_send_feature(port,
                                       BT_BNO_REPORT_MAGNETIC_FIELD_CALIBRATED,
                                       BT_BNO_MAG_INTERVAL_US);
            if (sent) {
                port->startup_flags &= (uint8_t)(
                    UINT8_MAX ^ BT_BNO_STARTUP_MAG_VERIFIED);
                port->action = BT_BNO_ACTION_VERIFY_MAG;
                port->state = BT_BNO_NEED_BUFFER_QUERY;
                port->next_action_ms = now_ms + 10U;
            }
            break;
        case BT_BNO_ACTION_VERIFY_MAG:
            sent = bt_bno_send_get_feature(
                port, BT_BNO_REPORT_MAGNETIC_FIELD_CALIBRATED);
            if (sent) {
                memset(port->report_seen, 0, sizeof(port->report_seen));
                port->state = BT_BNO_WAIT_FEATURE_RESPONSE;
            }
            break;
        case BT_BNO_ACTION_SOFTWARE_RESET: {
            sent = bt_bno_port_request_software_reset(port, now_ms);
            break;
        }
        default:
            break;
    }
    if (sent) {
        port->state_started_ms = now_ms;
    }
    return sent;
}

static bool bt_bno_all_reports_fresh(const bt_bno_port_t *port,
                                     uint32_t now_ms)
{
    return port->report_seen[BT_BNO_KIND_ACCELEROMETER] &&
           port->report_seen[BT_BNO_KIND_GYROSCOPE] &&
           port->report_seen[BT_BNO_KIND_MAGNETOMETER] &&
           ((uint32_t)(now_ms - port->last_report_ms[BT_BNO_KIND_ACCELEROMETER]) <= 30U) &&
           ((uint32_t)(now_ms - port->last_report_ms[BT_BNO_KIND_GYROSCOPE]) <= 30U) &&
           ((uint32_t)(now_ms - port->last_report_ms[BT_BNO_KIND_MAGNETOMETER]) <= 60U);
}

static uint16_t bt_bno_stale_slots(const bt_bno_port_t *port, uint32_t now_ms)
{
    uint32_t stale_slots = 1U;
    uint8_t kind;

    for (kind = 0U; kind < 3U; ++kind) {
        if (port->report_seen[kind]) {
            const uint32_t elapsed = now_ms - port->last_report_ms[kind];
            const uint32_t slots = (elapsed + 9U) / 10U;

            if (slots > stale_slots) {
                stale_slots = slots;
            }
        }
    }
    return (stale_slots > UINT16_MAX) ? UINT16_MAX : (uint16_t)stale_slots;
}

static void bt_bno_enter_recovery(bt_bno_port_t *port, uint32_t now_ms)
{
    const bool transport_ready =
        port->advertisement_seen &&
        ((port->startup_flags & BT_BNO_STARTUP_READY_MASK) ==
         BT_BNO_STARTUP_READY_MASK);

    if (!port->stale) {
        port->outage_started_ms = now_ms;
        if (port->event_callback != NULL) {
            port->event_callback(port->port_id, BT_CAN_EVENT_SENSOR_TIMEOUT,
                                 bt_bno_stale_slots(port, now_ms),
                                 port->callback_context);
        }
    }
    port->online = false;
    port->stale = true;
    port->initializing = true;
    ++port->recovery_count;
    if (port->recovery_stage < 2U) {
        ++port->recovery_stage;
    }
    if (!transport_ready) {
        port->recovery_stage = 2U;
    }
    port->state = BT_BNO_BACKOFF;
    port->last_packet_ms = now_ms;
    if (port->recovery_stage == 1U) {
        port->startup_flags &= (uint8_t)(
            UINT8_MAX ^ BT_BNO_STARTUP_FEATURES_MASK);
        port->action = BT_BNO_ACTION_SET_ACCEL;
        port->next_action_ms = now_ms + BT_BNO_FIRST_RECOVERY_DELAY_MS;
    } else {
        port->action = BT_BNO_ACTION_SOFTWARE_RESET;
        port->next_action_ms = now_ms + BT_BNO_RESET_RECOVERY_DELAY_MS;
    }
    port->state_started_ms = now_ms;
}

void bt_bno_port_tick(bt_bno_port_t *port,
                      uint32_t now_ms,
                      bool configuration_allowed)
{
    bool fresh;

    if (port == NULL) {
        return;
    }
    fresh = bt_bno_port_configuration_complete(port) &&
            bt_bno_all_reports_fresh(port, now_ms);
    if (fresh) {
        const bool recovered = !port->online && (port->outage_started_ms != 0U);

        port->online = true;
        port->stale = false;
        port->initializing = false;
        port->state = BT_BNO_ONLINE;
        port->recovery_stage = 0U;
        if (recovered && (port->event_callback != NULL)) {
            const uint32_t duration = (now_ms - port->outage_started_ms) / 10U;
            port->event_callback(port->port_id, BT_CAN_EVENT_SENSOR_RECOVERED,
                                 (duration > UINT16_MAX)
                                     ? UINT16_MAX
                                     : (uint16_t)duration,
                                 port->callback_context);
            port->outage_started_ms = 0U;
        }
        return;
    }

    if (!configuration_allowed) {
        return;
    }
    if (port->online && !fresh) {
        bt_bno_enter_recovery(port, now_ms);
        return;
    }
    if (!port->online && (port->state != BT_BNO_BACKOFF) &&
        ((uint32_t)(now_ms - port->last_packet_ms) >
         BT_BNO_INITIAL_REPORT_TIMEOUT_MS)) {
        bt_bno_enter_recovery(port, now_ms);
        return;
    }

    switch (port->state) {
        case BT_BNO_WAIT_ADVERTISEMENT:
            if (port->advertisement_seen) {
                port->state = BT_BNO_WAIT_READY;
                port->state_started_ms = now_ms;
            } else if ((uint32_t)(now_ms - port->state_started_ms) >
                       BT_BNO_ADVERTISEMENT_TIMEOUT_MS) {
                bt_bno_enter_recovery(port, now_ms);
            }
            break;
        case BT_BNO_WAIT_READY:
            if (port->advertisement_seen &&
                ((port->startup_flags & BT_BNO_STARTUP_READY_MASK) ==
                 BT_BNO_STARTUP_READY_MASK)) {
                port->startup_flags &= (uint8_t)(
                    UINT8_MAX ^ BT_BNO_STARTUP_FEATURES_MASK);
                port->action = BT_BNO_ACTION_SET_ACCEL;
                port->state = BT_BNO_NEED_BUFFER_QUERY;
                port->next_action_ms = now_ms;
            } else if ((uint32_t)(now_ms - port->state_started_ms) >
                       BT_BNO_READY_TIMEOUT_MS) {
                bt_bno_enter_recovery(port, now_ms);
            }
            break;
        case BT_BNO_NEED_BUFFER_QUERY:
            if ((int32_t)(now_ms - port->next_action_ms) >= 0) {
                if (bt_bno_send_buffer_query(port)) {
                    port->state = BT_BNO_WAIT_BUFFER_STATUS;
                    port->state_started_ms = now_ms;
                } else {
                    port->next_action_ms = now_ms + 10U;
                }
            }
            break;
        case BT_BNO_WAIT_BUFFER_STATUS:
            if (port->tx_credit != 0U) {
                if (!bt_bno_perform_action(port, now_ms)) {
                    port->state = BT_BNO_NEED_BUFFER_QUERY;
                    port->next_action_ms = now_ms + 10U;
                }
            } else if ((uint32_t)(now_ms - port->state_started_ms) >
                       BT_BNO_QUERY_TIMEOUT_MS) {
                port->state = BT_BNO_NEED_BUFFER_QUERY;
                port->next_action_ms = now_ms + 10U;
            }
            break;
        case BT_BNO_WAIT_FEATURE_RESPONSE: {
            uint8_t verified_flag = 0U;
            bt_bno_action_t next_action = BT_BNO_ACTION_SET_ACCEL;

            if (port->action == BT_BNO_ACTION_VERIFY_ACCEL) {
                verified_flag = BT_BNO_STARTUP_ACCEL_VERIFIED;
                next_action = BT_BNO_ACTION_SET_GYRO;
            } else if (port->action == BT_BNO_ACTION_VERIFY_GYRO) {
                verified_flag = BT_BNO_STARTUP_GYRO_VERIFIED;
                next_action = BT_BNO_ACTION_SET_MAG;
            } else if (port->action == BT_BNO_ACTION_VERIFY_MAG) {
                verified_flag = BT_BNO_STARTUP_MAG_VERIFIED;
            }

            if ((verified_flag != 0U) &&
                ((port->startup_flags & verified_flag) != 0U)) {
                if (port->action == BT_BNO_ACTION_VERIFY_MAG) {
                    port->state = BT_BNO_WAIT_REPORTS;
                    port->state_started_ms = now_ms;
                } else {
                    port->action = next_action;
                    port->state = BT_BNO_NEED_BUFFER_QUERY;
                    port->next_action_ms = now_ms + 10U;
                }
            } else if ((uint32_t)(now_ms - port->state_started_ms) >
                       BT_BNO_FEATURE_RESPONSE_TIMEOUT_MS) {
                bt_bno_enter_recovery(port, now_ms);
            }
            break;
        }
        case BT_BNO_WAIT_REPORTS:
            if ((uint32_t)(now_ms - port->state_started_ms) >
                BT_BNO_INITIAL_REPORT_TIMEOUT_MS) {
                bt_bno_enter_recovery(port, now_ms);
            }
            break;
        case BT_BNO_ONLINE:
            if ((uint32_t)(now_ms - port->last_packet_ms) >
                BT_BNO_PACKET_TIMEOUT_MS) {
                bt_bno_enter_recovery(port, now_ms);
            }
            break;
        case BT_BNO_BACKOFF:
            if ((int32_t)(now_ms - port->next_action_ms) >= 0) {
                if (port->action == BT_BNO_ACTION_SOFTWARE_RESET) {
                    if (!bt_bno_port_request_software_reset(port, now_ms)) {
                        port->next_action_ms =
                            now_ms + BT_BNO_RESET_RECOVERY_DELAY_MS;
                    }
                } else {
                    port->state = BT_BNO_NEED_BUFFER_QUERY;
                    port->next_action_ms = now_ms;
                }
            }
            break;
        default:
            bt_bno_enter_recovery(port, now_ms);
            break;
    }
}

void bt_bno_port_note_uart_error(bt_bno_port_t *port)
{
    if (port != NULL) {
        uint32_t combined;
        uint32_t bucket;

        ++port->uart_errors;
        combined = port->parser_errors + port->uart_errors;
        bucket = combined / BT_BNO_PARSER_EVENT_THRESHOLD;
        if ((port->event_callback != NULL) &&
            (bucket > port->error_event_bucket)) {
            port->error_event_bucket = bucket;
            port->event_callback(port->port_id,
                                 BT_CAN_EVENT_UART_PARSER_THRESHOLD,
                                 (uint16_t)combined,
                                 port->callback_context);
        }
        port->uart_in_frame = false;
        port->uart_escape = false;
        port->uart_frame_length = 0U;
    }
}

bool bt_bno_port_configuration_complete(const bt_bno_port_t *port)
{
    if (port == NULL) {
        return false;
    }
    return (((port->startup_flags & BT_BNO_STARTUP_FEATURES_MASK) ==
             BT_BNO_STARTUP_FEATURES_MASK) &&
            ((port->state == BT_BNO_WAIT_REPORTS) ||
             (port->state == BT_BNO_ONLINE)));
}
