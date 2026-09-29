#include "hub_board.h"

void bt_hub_board_gpio_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    /* Establish the inactive level before changing PB5 to an output. */
    HAL_GPIO_WritePin(BT_HUB_LED_GPIO_PORT, BT_HUB_LED_PIN, GPIO_PIN_RESET);

    gpio.Pin = BT_HUB_LED_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(BT_HUB_LED_GPIO_PORT, &gpio);

    gpio.Pin = BT_HUB_ID0_PIN | BT_HUB_ID1_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(BT_HUB_ID_GPIO_PORT, &gpio);

    /* PA13/PA14 are intentionally never initialized here; SWD stays available. */
}
uint8_t bt_hub_board_read_id(void)
{
    const uint8_t bit0 =
        (HAL_GPIO_ReadPin(BT_HUB_ID_GPIO_PORT, BT_HUB_ID0_PIN) == GPIO_PIN_SET) ? 1U : 0U;
    const uint8_t bit1 =
        (HAL_GPIO_ReadPin(BT_HUB_ID_GPIO_PORT, BT_HUB_ID1_PIN) == GPIO_PIN_SET) ? 1U : 0U;

    return (uint8_t)(bit0 | (uint8_t)(bit1 << 1U));
}

void bt_hub_board_set_led(bool on)
{
    HAL_GPIO_WritePin(BT_HUB_LED_GPIO_PORT,
                      BT_HUB_LED_PIN,
                      on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
