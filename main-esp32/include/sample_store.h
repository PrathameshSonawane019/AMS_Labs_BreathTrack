#ifndef BREATHTRACK_SAMPLE_STORE_H
#define BREATHTRACK_SAMPLE_STORE_H

#include <stdbool.h>
#include <stdint.h>

#include "breathtrack_types.h"

void bt_sample_store_init(void);
void bt_sample_store_publish(const bt_sensor_sample_t *sample);
bool bt_sample_store_snapshot(uint8_t global_sensor_id,
                              bt_sensor_sample_t *sample,
                              uint32_t *generation);

#endif
