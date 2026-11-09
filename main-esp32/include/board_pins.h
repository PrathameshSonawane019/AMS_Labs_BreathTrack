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

/* SSD1306 wiring confirmed on the populated controller on 2026-11-06. */
#ifndef BT_DISPLAY_PINS_VERIFIED
#define BT_DISPLAY_PINS_VERIFIED 0
#endif
#if (BT_DISPLAY_PINS_VERIFIED != 0) && (BT_DISPLAY_PINS_VERIFIED != 1)
#error "BT_DISPLAY_PINS_VERIFIED must be 0 or 1"
#endif
#ifndef BT_DISPLAY_SDA_GPIO
#define BT_DISPLAY_SDA_GPIO 21
#endif
#ifndef BT_DISPLAY_SCL_GPIO
#define BT_DISPLAY_SCL_GPIO 22
#endif
#ifndef BT_DISPLAY_I2C_ADDRESS
#define BT_DISPLAY_I2C_ADDRESS 0x3C
#endif

#if BT_DISPLAY_PINS_VERIFIED
#if (BT_DISPLAY_SDA_GPIO == BT_DISPLAY_SCL_GPIO) || \
    (BT_DISPLAY_SDA_GPIO == BT_TWAI_TX_GPIO) || \
    (BT_DISPLAY_SDA_GPIO == BT_TWAI_RX_GPIO) || \
    (BT_DISPLAY_SCL_GPIO == BT_TWAI_TX_GPIO) || \
    (BT_DISPLAY_SCL_GPIO == BT_TWAI_RX_GPIO)
#error "OLED pins must be distinct and must not overlap CAN pins"
#endif
#endif

#endif
