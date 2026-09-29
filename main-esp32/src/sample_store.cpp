#include "sample_store.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>

#include <cstring>

#include "breathtrack_can.h"

static portMUX_TYPE s_sample_lock = portMUX_INITIALIZER_UNLOCKED;
static bt_sensor_sample_t s_latest_samples[BT_CAN_HUB_COUNT * BT_CAN_PORT_COUNT];
static uint32_t s_generations[BT_CAN_HUB_COUNT * BT_CAN_PORT_COUNT];
static bool s_available[BT_CAN_HUB_COUNT * BT_CAN_PORT_COUNT];

void bt_sample_store_init(void)
{
    portENTER_CRITICAL(&s_sample_lock);
    std::memset(s_latest_samples, 0, sizeof(s_latest_samples));
    std::memset(s_generations, 0, sizeof(s_generations));
    std::memset(s_available, 0, sizeof(s_available));
    portEXIT_CRITICAL(&s_sample_lock);
}

void bt_sample_store_publish(const bt_sensor_sample_t *sample)
{
    if ((sample == nullptr) ||
        (sample->global_sensor_id >= (BT_CAN_HUB_COUNT * BT_CAN_PORT_COUNT))) {
        return;
    }

    portENTER_CRITICAL(&s_sample_lock);
    s_latest_samples[sample->global_sensor_id] = *sample;
    ++s_generations[sample->global_sensor_id];
    s_available[sample->global_sensor_id] = true;
    portEXIT_CRITICAL(&s_sample_lock);
}

bool bt_sample_store_snapshot(uint8_t global_sensor_id,
                              bt_sensor_sample_t *sample,
                              uint32_t *generation)
{
    bool available;

    if ((sample == nullptr) ||
        (global_sensor_id >= (BT_CAN_HUB_COUNT * BT_CAN_PORT_COUNT))) {
        return false;
    }

    portENTER_CRITICAL(&s_sample_lock);
    available = s_available[global_sensor_id];
    if (available) {
        *sample = s_latest_samples[global_sensor_id];
        if (generation != nullptr) {
            *generation = s_generations[global_sensor_id];
        }
    }
    portEXIT_CRITICAL(&s_sample_lock);
    return available;
}
