import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))

from telemetry_protocol import (
    HEADER,
    MAGIC,
    MESSAGE_SAMPLE_BATCH,
    RECORD,
    VERSION,
    TelemetryProtocolError,
    decode_sample_batch,
)


class TelemetryProtocolTests(unittest.TestCase):
    def make_payload(self):
        header = HEADER.pack(MAGIC, VERSION, MESSAGE_SAMPLE_BATCH, 1, 42, 7)
        record = RECORD.pack(
            5, 1, 2, 3, 513, 123456,
            1000, -250, 42,
            900, -1800, 45,
            100, -50, 25,
            0x3F,
        )
        return header + record

    def test_decodes_identity_timestamp_values_and_units(self):
        decoded = decode_sample_batch(self.make_payload())
        sample = decoded["samples"][0]

        self.assertEqual(decoded["sessionId"], 42)
        self.assertEqual(decoded["batchSequence"], 7)
        self.assertEqual(sample["globalSensorId"], 5)
        self.assertEqual(sample["hubId"], 1)
        self.assertEqual(sample["portId"], 2)
        self.assertEqual(sample["sampleCounter"], 513)
        self.assertEqual(sample["timestampUs"], 123456)
        self.assertEqual(sample["accelMg"], [1000, -250, 42])
        self.assertAlmostEqual(sample["accel"][0], 9.80665)
        self.assertAlmostEqual(sample["gyro"][0], 0.1570796327)
        self.assertEqual(sample["mag"], [10.0, -5.0, 2.5])

    def test_rejects_truncated_batch(self):
        with self.assertRaises(TelemetryProtocolError):
            decode_sample_batch(self.make_payload()[:-1])

    def test_rejects_identity_mismatch(self):
        header = HEADER.pack(MAGIC, VERSION, MESSAGE_SAMPLE_BATCH, 1, 1, 1)
        bad_record = RECORD.pack(6, 1, 2, 0, 0, 0, *([0] * 9), 0)
        with self.assertRaises(TelemetryProtocolError):
            decode_sample_batch(header + bad_record)

    def test_record_wire_size_is_stable(self):
        self.assertEqual(HEADER.size, 16)
        self.assertEqual(RECORD.size, 36)


if __name__ == "__main__":
    unittest.main()
