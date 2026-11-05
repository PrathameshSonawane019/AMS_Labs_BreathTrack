#include <stdbool.h>
#include <stdint.h>

#include "bno_shtp.h"
#include "breathtrack_can.h"
#include "hub_board.h"
#include "hub_core.h"
#include "hub_status.h"
#include "hub_transport.h"
#include "stm32g0xx_hal.h"

#define BT_HUB_REQUIRED_CLOCK_HZ 48000000UL
#define BT_HUB_BNO_POWER_SETTLE_MS 250UL
#define BT_HUB_BNO_RESET_SETTLE_MS 250UL
#define BT_HUB_SENSOR_STARTUP_SLOT_MS 5000UL

volatile bt_hub_status_t g_bt_hub_status;

static bt_hub_core_t g_hub;
static bt_bno_port_t g_bno_ports[BT_BNO_PORT_COUNT];
/* Logical electrical ports 0/1/2 are J4/J5/J6. These identity transforms are
 * placeholders until the produced sensor mountings are measured. */
static const bt_bno_axis_transform_t g_axis_transforms[BT_BNO_PORT_COUNT] = {
    {{0U, 1U, 2U}, {1, 1, 1}},
    {{0U, 1U, 2U}, {1, 1, 1}},
    {{0U, 1U, 2U}, {1, 1, 1}},
};

static bool bt_hub_configure_clock(uint32_t pll_source);
static bool bt_hub_reset_was_watchdog(uint32_t reset_flags_raw);
static uint16_t bt_hub_compress_reset_cause(uint32_t reset_flags_raw);
static uint8_t bt_hub_read_stable_id(bool *stable);
static void bt_hub_measurement_callback(uint8_t port_id,
                                        const bt_bno_measurement_t *measurement,
                                        void *context);
static void bt_hub_sensor_event_callback(uint8_t port_id,
                                         uint8_t event_code,
                                         uint16_t value,
                                         void *context);
static void bt_hub_refresh_debug_status(uint8_t live_id,
                                        bool clock_valid,
                                        bool transport_valid);

int main(void)
{
    /* The reset register must be sampled before HAL or clock initialization. */
    const uint32_t reset_flags_raw = RCC->CSR;
    const bool watchdog_reset = bt_hub_reset_was_watchdog(reset_flags_raw);
    bool hse_clock_valid;
    bool transport_valid = false;
    bool id_stable = false;
    bool transforms_valid = true;
    bool id_change_reported = false;
    bool id_unstable_reported = false;
    bool i2c_probe_complete[BT_BNO_PORT_COUNT] = {false, false, false};
    uint8_t hub_id;
    uint8_t port_id;
    uint32_t last_bus_off_count = 0U;
    uint32_t last_bus_recovered_count = 0U;
    uint32_t previous_led_ms;
    uint32_t startup_port_deadline_ms;
    uint8_t startup_port = 0U;
    bool startup_sequence_complete = false;
    bool led_on = false;

    HAL_Init();
    __HAL_RCC_CLEAR_RESET_FLAGS();

    hse_clock_valid = bt_hub_configure_clock(RCC_PLLSOURCE_HSE);
    if (!hse_clock_valid) {
        (void)bt_hub_configure_clock(RCC_PLLSOURCE_HSI);
    }

    bt_hub_board_gpio_init();
    hub_id = bt_hub_read_stable_id(&id_stable);
    for (port_id = 0U; port_id < BT_BNO_PORT_COUNT; ++port_id) {
        transforms_valid = transforms_valid &&
            bt_bno_axis_transform_valid(&g_axis_transforms[port_id]);
    }
    if (HAL_RCC_GetSysClockFreq() == BT_HUB_REQUIRED_CLOCK_HZ) {
        transport_valid = bt_hub_transport_init();
    }

    bt_hub_core_init(&g_hub, hub_id, reset_flags_raw,
                     bt_hub_compress_reset_cause(reset_flags_raw),
                     watchdog_reset,
                     hse_clock_valid && id_stable && transport_valid &&
                         transforms_valid &&
                         (BT_HUB_MOUNTING_TRANSFORMS_VERIFIED != 0U),
                     HAL_GetTick());
    for (port_id = 0U; port_id < BT_BNO_PORT_COUNT; ++port_id) {
        bt_bno_port_init(&g_bno_ports[port_id], port_id,
                         &g_axis_transforms[port_id],
                         HAL_GetTick(), bt_hub_uart_write,
                         bt_hub_measurement_callback,
                         bt_hub_sensor_event_callback, &g_hub);
    }
    if (transport_valid) {
        /* All BNO085 reset pins are hard-wired high on Rev A. Give their
         * supplies, mode straps and crystals time to settle, then issue a
         * direct executable reset to each independent UART. The pause after
         * each reset exceeds the documented approximately 90 ms internal
         * initialization time before the next port is touched. */
        HAL_Delay(BT_HUB_BNO_POWER_SETTLE_MS);
        for (port_id = 0U; port_id < BT_BNO_PORT_COUNT; ++port_id) {
            (void)bt_bno_port_request_software_reset(
                &g_bno_ports[port_id], HAL_GetTick());
            HAL_Delay(BT_HUB_BNO_RESET_SETTLE_MS);
        }
    }

    g_bt_hub_status.magic = BT_HUB_STATUS_MAGIC;
    g_bt_hub_status.version = BT_HUB_STATUS_VERSION;
    g_bt_hub_status.size = (uint16_t)sizeof(g_bt_hub_status);
    g_bt_hub_status.reset_flags_raw = reset_flags_raw;
    g_bt_hub_status.system_clock_hz = HAL_RCC_GetSysClockFreq();
    g_bt_hub_status.hub_id_latched = hub_id;
    previous_led_ms = HAL_GetTick();
    startup_port_deadline_ms =
        HAL_GetTick() + BT_HUB_SENSOR_STARTUP_SLOT_MS;

    for (;;) {
        const uint32_t now_ms = HAL_GetTick();
        const uint32_t now_us = transport_valid ? bt_hub_time_us() : 0U;
        const uint8_t live_id = bt_hub_board_read_id();
        bt_hub_can_rx_item_t received;
        bt_can_frame_t outgoing;

        if (transport_valid) {
            bt_hub_uart_service_dma(g_bno_ports, now_ms);
            while (bt_hub_can_receive(&received)) {
                (void)bt_hub_core_ingest_can(&g_hub, &received.frame,
                                              received.receive_local_us,
                                              now_ms);
            }
            bt_hub_can_service_recovery(now_ms);
        }

        for (port_id = 0U; port_id < BT_BNO_PORT_COUNT; ++port_id) {
            const bool port_configuration_allowed =
                transport_valid &&
                (startup_sequence_complete ||
                 (port_id == startup_port) ||
                 g_bno_ports[port_id].online);

            bt_bno_port_tick(&g_bno_ports[port_id], now_ms,
                             port_configuration_allowed);
            bt_hub_core_update_port(&g_hub, port_id,
                                    g_bno_ports[port_id].online,
                                    g_bno_ports[port_id].initializing,
                                    g_bno_ports[port_id].stale,
                                    g_bno_ports[port_id].accuracy,
                                    g_bno_ports[port_id].reset_attempts,
                                    g_bno_ports[port_id].parser_errors,
                                    g_bno_ports[port_id].uart_errors);
            if (transport_valid && !i2c_probe_complete[port_id] &&
                !g_bno_ports[port_id].online &&
                (g_bno_ports[port_id].uart_bytes == 0U) &&
                (g_bno_ports[port_id].reset_attempts >= 3U)) {
                g_bt_hub_status.sensor_i2c_probe[port_id] =
                    bt_hub_uart_probe_i2c_mode(port_id);
                g_bt_hub_status.sensor_i2c_probe_done_mask |=
                    (uint8_t)(1U << port_id);
                i2c_probe_complete[port_id] = true;
            }
        }
        if (!startup_sequence_complete && transport_valid &&
            (g_bno_ports[startup_port].online ||
             ((int32_t)(now_ms - startup_port_deadline_ms) >= 0))) {
            if ((uint8_t)(startup_port + 1U) < BT_BNO_PORT_COUNT) {
                ++startup_port;
                startup_port_deadline_ms =
                    now_ms + BT_HUB_SENSOR_STARTUP_SLOT_MS;
            } else {
                startup_sequence_complete = true;
            }
        }

        while (last_bus_off_count != g_bt_fdcan_bus_off_events) {
            ++last_bus_off_count;
            bt_hub_core_note_bus_off(&g_hub, now_ms);
        }
        while (last_bus_recovered_count != g_bt_fdcan_recovered_events) {
            ++last_bus_recovered_count;
            bt_hub_core_note_bus_recovered(&g_hub, now_ms);
        }
        if (transport_valid) {
            bt_hub_core_set_error_passive(
                &g_hub, (hfdcan1.Instance->PSR & FDCAN_PSR_EP) != 0U);
        }

        if ((live_id != hub_id) && !id_change_reported) {
            id_change_reported = true;
            bt_hub_core_set_configuration_valid(&g_hub, false, 1U);
        }
        if (!id_stable && !id_unstable_reported &&
            !g_hub.boot_event_pending) {
            id_unstable_reported = true;
            bt_hub_core_note_sensor_event(&g_hub,
                                          BT_CAN_EVENT_CONFIG_INVALID,
                                          BT_CAN_EVENT_HUB_PORT, 3U,
                                          BT_CAN_SEVERITY_ERROR,
                                          BT_CAN_EVENT_STATE_ENTERED |
                                              BT_CAN_EVENT_LATCHED);
        }

        bt_hub_core_tick(&g_hub, now_ms, now_us,
                         transport_valid && bt_hub_can_tx_idle());
        if (transport_valid) {
            while (bt_hub_core_tx_peek(&g_hub, &outgoing) &&
                   bt_hub_can_transmit(&outgoing)) {
                bt_hub_core_tx_commit(&g_hub);
            }
        }

        if ((uint32_t)(now_ms - previous_led_ms) >=
            ((g_hub.configuration_valid && transport_valid)
                 ? BT_HUB_LED_NORMAL_TOGGLE_MS
                 : BT_HUB_LED_FAULT_TOGGLE_MS)) {
            previous_led_ms = now_ms;
            led_on = !led_on;
            bt_hub_board_set_led(led_on);
        }

        bt_hub_refresh_debug_status(live_id, hse_clock_valid,
                                    transport_valid);
    }
}

static bool bt_hub_configure_clock(uint32_t pll_source)
{
    RCC_OscInitTypeDef oscillator = {0};
    RCC_ClkInitTypeDef clock = {0};

    oscillator.OscillatorType = (pll_source == RCC_PLLSOURCE_HSE)
                                    ? RCC_OSCILLATORTYPE_HSE
                                    : RCC_OSCILLATORTYPE_HSI;
    oscillator.HSEState = (pll_source == RCC_PLLSOURCE_HSE)
                              ? RCC_HSE_ON
                              : RCC_HSE_OFF;
    oscillator.HSIState = RCC_HSI_ON;
    oscillator.HSIDiv = RCC_HSI_DIV1;
    oscillator.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    oscillator.PLL.PLLState = RCC_PLL_ON;
    oscillator.PLL.PLLSource = pll_source;
    oscillator.PLL.PLLM = RCC_PLLM_DIV2;
    oscillator.PLL.PLLN = 12U;
    oscillator.PLL.PLLP = RCC_PLLP_DIV2;
    oscillator.PLL.PLLQ = RCC_PLLQ_DIV2;
    oscillator.PLL.PLLR = RCC_PLLR_DIV2;
    if (HAL_RCC_OscConfig(&oscillator) != HAL_OK) {
        return false;
    }

    clock.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                      RCC_CLOCKTYPE_PCLK1;
    clock.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clock.APB1CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clock, FLASH_LATENCY_2) != HAL_OK) {
        return false;
    }
    SystemCoreClockUpdate();
    return HAL_RCC_GetSysClockFreq() == BT_HUB_REQUIRED_CLOCK_HZ;
}

static bool bt_hub_reset_was_watchdog(uint32_t reset_flags_raw)
{
    return (reset_flags_raw & (RCC_CSR_IWDGRSTF | RCC_CSR_WWDGRSTF)) != 0U;
}

static uint16_t bt_hub_compress_reset_cause(uint32_t reset_flags_raw)
{
    uint16_t compressed = 0U;
    const uint32_t known = RCC_CSR_PWRRSTF | RCC_CSR_PINRSTF |
                           RCC_CSR_SFTRSTF | RCC_CSR_IWDGRSTF |
                           RCC_CSR_WWDGRSTF | RCC_CSR_LPWRRSTF |
                           RCC_CSR_OBLRSTF;

    if ((reset_flags_raw & RCC_CSR_PWRRSTF) != 0U) {
        compressed |= (uint16_t)(1U << 0U);
    }
    if ((reset_flags_raw & RCC_CSR_PINRSTF) != 0U) {
        compressed |= (uint16_t)(1U << 1U);
    }
    if ((reset_flags_raw & RCC_CSR_SFTRSTF) != 0U) {
        compressed |= (uint16_t)(1U << 2U);
    }
    if ((reset_flags_raw & RCC_CSR_IWDGRSTF) != 0U) {
        compressed |= (uint16_t)(1U << 3U);
    }
    if ((reset_flags_raw & RCC_CSR_WWDGRSTF) != 0U) {
        compressed |= (uint16_t)(1U << 4U);
    }
    if ((reset_flags_raw & RCC_CSR_LPWRRSTF) != 0U) {
        compressed |= (uint16_t)(1U << 5U);
    }
    if ((reset_flags_raw & RCC_CSR_OBLRSTF) != 0U) {
        compressed |= (uint16_t)(1U << 6U);
    }
    if ((reset_flags_raw & (0xFF000000UL & ~known)) != 0U) {
        compressed |= (uint16_t)(1U << 7U);
    }
    return compressed;
}

static uint8_t bt_hub_read_stable_id(bool *stable)
{
    const uint8_t first = bt_hub_board_read_id();
    uint8_t sample;

    *stable = true;
    for (sample = 0U; sample < 8U; ++sample) {
        HAL_Delay(1U);
        if (bt_hub_board_read_id() != first) {
            *stable = false;
        }
    }
    return first;
}

static void bt_hub_measurement_callback(uint8_t port_id,
                                        const bt_bno_measurement_t *measurement,
                                        void *context)
{
    bt_hub_core_t *hub = (bt_hub_core_t *)context;

    if ((hub == NULL) || (measurement == NULL)) {
        return;
    }
    (void)bt_hub_core_ingest_measurement(
        hub, port_id, measurement->kind,
        measurement->x, measurement->y, measurement->z,
        measurement->accuracy, measurement->measurement_time_us,
        HAL_GetTick(), measurement->timing_estimated,
        measurement->saturated);
}

static void bt_hub_sensor_event_callback(uint8_t port_id,
                                         uint8_t event_code,
                                         uint16_t value,
                                         void *context)
{
    bt_hub_core_t *hub = (bt_hub_core_t *)context;
    uint8_t severity = BT_CAN_SEVERITY_WARNING;
    uint8_t flags = BT_CAN_EVENT_STATE_ENTERED | BT_CAN_EVENT_LATCHED |
                    BT_CAN_EVENT_DATA_LOSS;

    if (hub == NULL) {
        return;
    }
    if (event_code == BT_CAN_EVENT_SENSOR_RECOVERED) {
        severity = BT_CAN_SEVERITY_INFO;
        flags = BT_CAN_EVENT_DATA_LOSS;
    }
    bt_hub_core_note_sensor_event(hub, event_code, port_id, value,
                                  severity, flags);
}

static void bt_hub_refresh_debug_status(uint8_t live_id,
                                        bool clock_valid,
                                        bool transport_valid)
{
    uint8_t port_id;
    uint8_t online_mask = 0U;

    ++g_bt_hub_status.loop_count;
    g_bt_hub_status.can_rx_frames = g_hub.diagnostics.can_rx_frames;
    g_bt_hub_status.can_tx_pending = bt_hub_core_tx_pending(&g_hub);
    g_bt_hub_status.can_bus_off_count = g_hub.diagnostics.bus_off_count;
    g_bt_hub_status.hub_id_live = live_id;
    g_bt_hub_status.hub_state = (uint8_t)g_hub.state;
    g_bt_hub_status.configuration_valid = g_hub.configuration_valid ? 1U : 0U;
    g_bt_hub_status.clock_valid = clock_valid ? 1U : 0U;
    g_bt_hub_status.transport_valid = transport_valid ? 1U : 0U;
    g_bt_hub_status.watchdog_enabled = 0U;
    for (port_id = 0U; port_id < BT_BNO_PORT_COUNT; ++port_id) {
        if (g_bno_ports[port_id].online) {
            online_mask |= (uint8_t)(1U << port_id);
        }
        g_bt_hub_status.sensor_packets[port_id] =
            g_bno_ports[port_id].packets;
        g_bt_hub_status.sensor_parser_errors[port_id] =
            g_bno_ports[port_id].parser_errors;
    }
    g_bt_hub_status.sensor_online_mask = online_mask;
}
