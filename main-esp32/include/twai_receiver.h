#ifndef BREATHTRACK_TWAI_RECEIVER_H
#define BREATHTRACK_TWAI_RECEIVER_H

#include <stdbool.h>

#include "breathtrack_can.h"

bool bt_start_twai_transport(void);
bool bt_twai_receive_frame(bt_can_frame_t *frame);
bool bt_twai_transmit_frame(const bt_can_frame_t *frame);

#endif
