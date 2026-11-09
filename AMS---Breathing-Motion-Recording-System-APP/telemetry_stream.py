"""Relay complete telemetry batches without downsampling the recording stream."""
import json

from telemetry_protocol import decode_sample_batch


async def relay_sample_batch(payload, module_id, mac, latest_samples, broadcast):
    batch = decode_sample_batch(payload)
    for sample in batch["samples"]:
        sample["moduleId"] = module_id
        sample["mac"] = mac
        key = f"{module_id}_{sample['globalSensorId']}_{mac}"
        latest_samples[key] = sample
    await broadcast(json.dumps({
        "type": "sensorBatch",
        "sessionId": batch["sessionId"],
        "batchSequence": batch["batchSequence"],
        "moduleId": module_id,
        "mac": mac,
        "samples": batch["samples"],
    }, separators=(",", ":")))
