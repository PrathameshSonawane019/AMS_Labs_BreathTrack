import json
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
from telemetry_protocol import HEADER, MAGIC, MESSAGE_SAMPLE_BATCH, RECORD, VERSION, TelemetryProtocolError
from telemetry_stream import relay_sample_batch


def frame(sequence, count=16):
    records = []
    for index in range(count):
        counter = sequence * count + index
        records.append(RECORD.pack(0, 0, 0, 3, counter, counter * 10000,
                                   *([0] * 9), 3))
    return HEADER.pack(MAGIC, VERSION, MESSAGE_SAMPLE_BATCH, count, 1, sequence) + b"".join(records)


class RelayTests(unittest.IsolatedAsyncioTestCase):
    async def test_preserves_every_sample_in_immediately_adjacent_batches(self):
        cache, received = {}, []

        async def broadcast(message):
            received.extend(json.loads(message)["samples"])

        for sequence in range(100):
            await relay_sample_batch(frame(sequence), "main", "TEST", cache, broadcast)
        self.assertEqual(len(received), 1600)
        self.assertEqual([s["sampleCounter"] for s in received], list(range(1600)))
        self.assertEqual(cache["main_0_TEST"]["sampleCounter"], 1599)
        self.assertTrue(all(s["moduleId"] == "main" and s["mac"] == "TEST" for s in received))

    async def test_batch_envelope_preserves_session_and_sequence(self):
        received = []

        async def broadcast(message):
            received.append(json.loads(message))

        await relay_sample_batch(frame(7, 3), "main", "TEST", {}, broadcast)
        self.assertEqual(received[0]["type"], "sensorBatch")
        self.assertEqual(received[0]["sessionId"], 1)
        self.assertEqual(received[0]["batchSequence"], 7)
        self.assertEqual(len(received[0]["samples"]), 3)

    async def test_invalid_batch_does_not_partially_update_cache_or_broadcast(self):
        cache, received = {}, []

        async def broadcast(message):
            received.append(message)

        with self.assertRaises(TelemetryProtocolError):
            await relay_sample_batch(frame(0)[:-1], "main", "TEST", cache, broadcast)
        self.assertEqual(cache, {})
        self.assertEqual(received, [])
