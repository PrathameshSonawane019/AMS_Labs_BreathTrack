#ifndef BREATHTRACK_TYPES_H
#define BREATHTRACK_TYPES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BT_SENSOR_ACCELEROMETER = 0,
    BT_SENSOR_GYROSCOPE = 1,
    BT_SENSOR_MAGNETOMETER = 2
} bt_sensor_kind_t;

/* Application-layer validity flags. These are not CAN wire-format bits. */
#define BT_SAMPLE_VALID_ACCELEROMETER 0x00000001UL
#define BT_SAMPLE_VALID_GYROSCOPE 0x00000002UL
#define BT_SAMPLE_VALID_MAGNETOMETER 0x00000004UL
#define BT_SAMPLE_TIMING_ESTIMATED 0x00000008UL
#define BT_SAMPLE_HUB_SYNCED 0x00000010UL
#define BT_SAMPLE_SENSOR_ONLINE 0x00000020UL
#define BT_SAMPLE_SATURATED 0x00000040UL
#define BT_SAMPLE_GAP_BEFORE 0x00000080UL

/*
 * Aggregate application-level sample produced by the ESP32 CAN aggregator.
 * This is deliberately not an on-wire CAN payload.  The aggregator combines
 * the three vector frames for one physical BNO085 into this compatibility
 * object before handing data to display, recording, web, or analysis code.
 */
typedef struct {
    uint8_t global_sensor_id;
    uint8_t hub_id;
    uint8_t port_id;
    uint8_t accuracy;
    uint16_t sample_counter;
    uint64_t timestamp_us;
    int16_t accel_mg[3];
    int16_t gyro_cdeg_s[3];
    int16_t mag_dut[3];
    uint32_t validity_flags;
} bt_sensor_sample_t;

#ifdef __cplusplus
}
#endif

#endif
