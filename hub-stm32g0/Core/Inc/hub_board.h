#ifndef BREATHTRACK_HUB_BOARD_H
#define BREATHTRACK_HUB_BOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "stm32g0xx_hal.h"

#ifdef __cplusplus
extern "C" {
#endif
/* Confirmed from the Rev A KiCad net data. The status LED is active high. */
#define BT_HUB_LED_GPIO_PORT GPIOB
#define BT_HUB_LED_PIN GPIO_PIN_5

/* External 10 kohm pull-downs make an open switch read as zero. */
#define BT_HUB_ID_GPIO_PORT GPIOC
#define BT_HUB_ID0_PIN GPIO_PIN_6
#define BT_HUB_ID1_PIN GPIO_PIN_7

/* Change only after the produced module/harness mounting axes are measured. */
#define BT_HUB_MOUNTING_TRANSFORMS_VERIFIED 0U

#define BT_HUB_LED_NORMAL_TOGGLE_MS 500U
#define BT_HUB_LED_FAULT_TOGGLE_MS 100U

void bt_hub_board_gpio_init(void);
uint8_t bt_hub_board_read_id(void);
void bt_hub_board_set_led(bool on);

#ifdef __cplusplus
}
#endif

#endif
