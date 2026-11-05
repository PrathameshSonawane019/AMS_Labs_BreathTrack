"""BreathTrack ESP32-to-backend telemetry protocol v2.

This module only decodes and validates live data. It performs no database I/O.
"""

import math
import struct


MAGIC = b"BTWS"
VERSION = 2
MESSAGE_SAMPLE_BATCH = 1
HEADER = struct.Struct("<4sBBHII")
RECORD = struct.Struct("<BBBBHQ9hI")
MAX_RECORDS_PER_BATCH = 64
KNOWN_VALIDITY_FLAGS = 0xFF


class TelemetryProtocolError(ValueError):
    """Raised when a telemetry frame is malformed or unsupported."""


def decode_sample_batch(payload: bytes) -> dict:
    if len(payload) < HEADER.size:
        raise TelemetryProtocolError("telemetry header is truncated")

    magic, version, message_type, count, session_id, batch_sequence = HEADER.unpack_from(payload)
    if magic != MAGIC:
        raise TelemetryProtocolError("invalid telemetry magic")
    if version != VERSION:
        raise TelemetryProtocolError(f"unsupported telemetry version {version}")
    if message_type != MESSAGE_SAMPLE_BATCH:
        raise TelemetryProtocolError(f"unsupported telemetry message type {message_type}")
    if count == 0 or count > MAX_RECORDS_PER_BATCH:
        raise TelemetryProtocolError(f"invalid telemetry record count {count}")

    expected_size = HEADER.size + count * RECORD.size
    if len(payload) != expected_size:
        raise TelemetryProtocolError(
            f"invalid telemetry length {len(payload)}; expected {expected_size}"
        )

    samples = []
    offset = HEADER.size
    for _ in range(count):
        values = RECORD.unpack_from(payload, offset)
        offset += RECORD.size
        (
            global_sensor_id,
            hub_id,
            port_id,
            accuracy,
            sample_counter,
            timestamp_us,
            accel_x,
            accel_y,
            accel_z,
            gyro_x,
            gyro_y,
            gyro_z,
            mag_x,
            mag_y,
            mag_z,
            validity_flags,
        ) = values

        if hub_id >= 4 or port_id >= 3 or global_sensor_id != hub_id * 3 + port_id:
            raise TelemetryProtocolError("invalid hub/port/global sensor identity")
        if accuracy > 3:
            raise TelemetryProtocolError(f"invalid accuracy {accuracy}")
        if validity_flags & ~KNOWN_VALIDITY_FLAGS:
            raise TelemetryProtocolError("unknown sample validity flags")

        accel_mg = [accel_x, accel_y, accel_z]
        gyro_cdeg_s = [gyro_x, gyro_y, gyro_z]
        mag_dut = [mag_x, mag_y, mag_z]
        samples.append(
            {
                "type": "sensorSample",
                "sessionId": session_id,
                "batchSequence": batch_sequence,
                "globalSensorId": global_sensor_id,
                "hubId": hub_id,
                "portId": port_id,
                "sensorId": str(global_sensor_id),
                "accuracy": accuracy,
                "sampleCounter": sample_counter,
                "timestampUs": timestamp_us,
                "validityFlags": validity_flags,
                "accelMg": accel_mg,
                "gyroCdegS": gyro_cdeg_s,
                "magDut": mag_dut,
                "accel": [value * 0.00980665 for value in accel_mg],
                "gyro": [value * math.pi / 18000.0 for value in gyro_cdeg_s],
                "mag": [value / 10.0 for value in mag_dut],
            }
        )

    return {
        "version": version,
        "sessionId": session_id,
        "batchSequence": batch_sequence,
        "samples": samples,
    }
