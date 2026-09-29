#include <Arduino.h>

#include "board_pins.h"
#include "breathtrack_can.h"
#include "main_status.h"
#include "twai_receiver.h"

volatile bt_main_status_t g_bt_main_status = {
    BT_MAIN_STATUS_MAGIC,
    BT_CAN_PROTOCOL_VERSION,
    0u,
    BT_TWAI_PINS_VERIFIED,
    BT_MAIN_BOOTING,
    0u,
    0u,
    0u,
    0u,
    0u,
    0u,
    0u,
    0u,
    0u,
    0u,
};

static bool codec_self_test()
{
    const bt_can_vector_t expected = {1000, -250, 42, 513u};
    bt_can_frame_t frame = {};
    bt_can_route_t route = {};
    bt_can_vector_t decoded = {};
    const uint8_t golden[BT_CAN_FRAME_LENGTH] = {0xE8u, 0x03u, 0x06u, 0xFFu,
                                                 0x2Au, 0x00u, 0x01u, 0x02u};

    if (bt_can_pack_vector(2u, 1u, BT_CAN_SENSOR_GYROSCOPE, &expected, &frame) != BT_CAN_OK) {
        return false;
    }
    if ((frame.id != 0x149u) || (frame.length != BT_CAN_FRAME_LENGTH)) {
        return false;
    }
    for (size_t index = 0; index < BT_CAN_FRAME_LENGTH; ++index) {
        if (frame.data[index] != golden[index]) {
            return false;
        }
    }
    if (bt_can_unpack_vector(&frame, &route, &decoded) != BT_CAN_OK) {
        return false;
    }
    return (route.hub_id == 2u) && (route.port_id == 1u) &&
           (route.sensor_type == BT_CAN_SENSOR_GYROSCOPE) &&
           (decoded.x == expected.x) && (decoded.y == expected.y) &&
           (decoded.z == expected.z) &&
           (decoded.sample_counter == expected.sample_counter);
}

void setup()
{
    Serial.begin(115200);
    delay(100);

    g_bt_main_status.codec_self_test_ok = codec_self_test() ? 1u : 0u;
    Serial.printf("BreathTrack main Phase 1, CAN protocol v%u\n", BT_CAN_PROTOCOL_VERSION);

#if BT_TWAI_PINS_VERIFIED
    if (bt_start_twai_receiver()) {
        Serial.printf("TWAI receiving at 1 Mbit/s: TX GPIO%d, RX GPIO%d\n",
                      BT_TWAI_TX_GPIO, BT_TWAI_RX_GPIO);
    }
#else
    g_bt_main_status.state = BT_MAIN_PINS_NOT_VERIFIED;
    Serial.println("TWAI intentionally disabled: verify J4 pads 8/9 to the populated ESP32 first.");
#endif
}

void loop()
{
    delay(1000);
}
