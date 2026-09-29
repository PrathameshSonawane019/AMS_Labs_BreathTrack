#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "breathtrack_can.h"
#include "hub_board.h"
#include "smoke_status.h"
#include "stm32g0xx_hal.h"

#define BT_HUB_FIRMWARE_MAJOR 0U
#define BT_HUB_FIRMWARE_MINOR 1U

volatile bt_hub_smoke_status_t g_bt_hub_smoke_status;

static bool bt_hub_try_hse16_clock(void);
static bool bt_hub_select_hsi16_clock(void);
static void bt_hub_build_heartbeat_preview(uint32_t reset_flags_raw);
static bool bt_hub_reset_was_watchdog(uint32_t reset_flags_raw);

int main(void)
{
    /* This must remain the first peripheral-register read in main(). */
    const uint32_t reset_flags_raw = RCC->CSR;
    uint32_t previous_toggle_ms;
    bool led_on = false;

    g_bt_hub_smoke_status.reset_flags_raw = reset_flags_raw;

    HAL_Init();
    __HAL_RCC_CLEAR_RESET_FLAGS();

    g_bt_hub_smoke_status.magic = BT_HUB_SMOKE_MAGIC;
    g_bt_hub_smoke_status.status_version = BT_HUB_SMOKE_STATUS_VERSION;
    g_bt_hub_smoke_status.status_size = (uint16_t)sizeof(g_bt_hub_smoke_status);

    if (bt_hub_try_hse16_clock()) {
        g_bt_hub_smoke_status.hse_ready = 1U;
    } else {
        g_bt_hub_smoke_status.hse_ready = 0U;
        g_bt_hub_smoke_status.fault_flags |= BT_HUB_FAULT_HSE_FALLBACK;
        if (!bt_hub_select_hsi16_clock()) {
            g_bt_hub_smoke_status.fault_flags |= BT_HUB_FAULT_CLOCK_CONFIG;
        }
    }

    g_bt_hub_smoke_status.system_clock_hz = HAL_RCC_GetSysClockFreq();

    bt_hub_board_gpio_init();
    g_bt_hub_smoke_status.hub_id_latched = bt_hub_board_read_id();
    g_bt_hub_smoke_status.hub_id_live = g_bt_hub_smoke_status.hub_id_latched;

    bt_hub_build_heartbeat_preview(reset_flags_raw);
    previous_toggle_ms = HAL_GetTick();

    for (;;) {
        const uint32_t now_ms = HAL_GetTick();
        const uint32_t toggle_period_ms =
            (g_bt_hub_smoke_status.fault_flags == 0U)
                ? BT_HUB_LED_NORMAL_TOGGLE_MS
                : BT_HUB_LED_FAULT_TOGGLE_MS;
        const uint8_t live_id = bt_hub_board_read_id();

        g_bt_hub_smoke_status.tick_ms = now_ms;
        g_bt_hub_smoke_status.loop_count++;
        g_bt_hub_smoke_status.hub_id_live = live_id;

        if (live_id != g_bt_hub_smoke_status.hub_id_latched) {
            g_bt_hub_smoke_status.fault_flags |= BT_HUB_FAULT_ID_CHANGED;
        }

        if ((uint32_t)(now_ms - previous_toggle_ms) >= toggle_period_ms) {
            previous_toggle_ms = now_ms;
            led_on = !led_on;
            bt_hub_board_set_led(led_on);
        }
    }
}
static bool bt_hub_try_hse16_clock(void)
{
    RCC_OscInitTypeDef oscillator = {0};
    RCC_ClkInitTypeDef clock = {0};

    oscillator.OscillatorType = RCC_OSCILLATORTYPE_HSE | RCC_OSCILLATORTYPE_HSI;
    oscillator.HSEState = RCC_HSE_ON;
    oscillator.HSIState = RCC_HSI_ON;
    oscillator.HSIDiv = RCC_HSI_DIV1;
    oscillator.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    oscillator.PLL.PLLState = RCC_PLL_NONE;

    if (HAL_RCC_OscConfig(&oscillator) != HAL_OK) {
        return false;
    }

    clock.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_PCLK1;
    clock.SYSCLKSource = RCC_SYSCLKSOURCE_HSE;
    clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clock.APB1CLKDivider = RCC_HCLK_DIV1;

    if (HAL_RCC_ClockConfig(&clock, FLASH_LATENCY_0) != HAL_OK) {
        return false;
    }

    SystemCoreClockUpdate();
    return HAL_RCC_GetSysClockFreq() == HSE_VALUE;
}

static bool bt_hub_select_hsi16_clock(void)
{
    RCC_OscInitTypeDef oscillator = {0};
    RCC_ClkInitTypeDef clock = {0};

    oscillator.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    oscillator.HSIState = RCC_HSI_ON;
    oscillator.HSIDiv = RCC_HSI_DIV1;
    oscillator.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    oscillator.PLL.PLLState = RCC_PLL_NONE;

    if (HAL_RCC_OscConfig(&oscillator) != HAL_OK) {
        return false;
    }

    clock.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_PCLK1;
    clock.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
    clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clock.APB1CLKDivider = RCC_HCLK_DIV1;

    if (HAL_RCC_ClockConfig(&clock, FLASH_LATENCY_0) != HAL_OK) {
        return false;
    }

    SystemCoreClockUpdate();
    return HAL_RCC_GetSysClockFreq() == HSI_VALUE;
}

static void bt_hub_build_heartbeat_preview(uint32_t reset_flags_raw)
{
    bt_can_heartbeat_t heartbeat = {0};
    bt_can_frame_t frame = {0};
    bt_can_result_t result;
    uint8_t packed_accuracy = 0U;
    size_t index;

    result = bt_can_pack_accuracy(0U, 0U, 0U, &packed_accuracy);
    if (result != BT_CAN_OK) {
        g_bt_hub_smoke_status.fault_flags |= BT_HUB_FAULT_HEARTBEAT_CODEC;
        return;
    }

    heartbeat.firmware_major = BT_HUB_FIRMWARE_MAJOR;
    heartbeat.firmware_minor = BT_HUB_FIRMWARE_MINOR;
    heartbeat.online_mask = 0U;
    heartbeat.packed_accuracy = packed_accuracy;
    heartbeat.uart_error_low = 0U;
    heartbeat.can_drop_low = 0U;
    heartbeat.flags = bt_hub_reset_was_watchdog(reset_flags_raw)
                          ? BT_CAN_HEARTBEAT_WATCHDOG_RESET_HISTORY
                          : 0U;

    result = bt_can_pack_heartbeat(g_bt_hub_smoke_status.hub_id_latched,
                                   &heartbeat,
                                   &frame);
    if (result != BT_CAN_OK) {
        g_bt_hub_smoke_status.fault_flags |= BT_HUB_FAULT_HEARTBEAT_CODEC;
        return;
    }

    g_bt_hub_smoke_status.heartbeat_can_id = frame.id;
    g_bt_hub_smoke_status.heartbeat_length = frame.length;
    for (index = 0U; index < BT_CAN_FRAME_LENGTH; ++index) {
        g_bt_hub_smoke_status.heartbeat_data[index] = frame.data[index];
    }
}

static bool bt_hub_reset_was_watchdog(uint32_t reset_flags_raw)
{
    uint32_t watchdog_mask = 0U;

#ifdef RCC_CSR_IWDGRSTF
    watchdog_mask |= RCC_CSR_IWDGRSTF;
#endif
#ifdef RCC_CSR_WWDGRSTF
    watchdog_mask |= RCC_CSR_WWDGRSTF;
#endif

    return (reset_flags_raw & watchdog_mask) != 0U;
}
