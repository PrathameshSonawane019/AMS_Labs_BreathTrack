#ifndef BREATHTRACK_MAIN_BOARD_PINS_H
#define BREATHTRACK_MAIN_BOARD_PINS_H

/*
 * RevA carrier J4 pad 8 (CAN_TX) and pad 9 (CAN_RX) strongly map to the
 * historical ESP32 DevKit GPIO25/GPIO26 footprint. Keep TWAI disabled until
 * continuity is measured on the exact populated module.
 */
#ifndef BT_TWAI_TX_GPIO
#define BT_TWAI_TX_GPIO 25
#endif
#ifndef BT_TWAI_RX_GPIO
#define BT_TWAI_RX_GPIO 26
#endif

#ifndef BT_TWAI_PINS_VERIFIED
#define BT_TWAI_PINS_VERIFIED 0
#endif

#if (BT_TWAI_PINS_VERIFIED != 0) && (BT_TWAI_PINS_VERIFIED != 1)
#error "BT_TWAI_PINS_VERIFIED must be 0 or 1"
#endif

#endif
