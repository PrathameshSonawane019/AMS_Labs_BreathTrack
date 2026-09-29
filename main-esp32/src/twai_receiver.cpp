#include "twai_receiver.h"

#include <Arduino.h>
#include <driver/twai.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "board_pins.h"
#include "breathtrack_can.h"
#include "main_status.h"

#if BT_TWAI_PINS_VERIFIED
static QueueHandle_t s_application_rx_queue = nullptr;

static void handle_twai_alerts()
{
    uint32_t alerts = 0u;

    while (twai_read_alerts(&alerts, 0u) == ESP_OK) {
        if ((alerts & TWAI_ALERT_RX_QUEUE_FULL) != 0u) {
            ++g_bt_main_status.rx_queue_full_alerts;
        }
        if ((alerts & TWAI_ALERT_ERR_PASS) != 0u) {
            ++g_bt_main_status.error_passive_alerts;
        }
        if ((alerts & TWAI_ALERT_BUS_OFF) != 0u) {
            ++g_bt_main_status.bus_off_events;
            g_bt_main_status.state = BT_MAIN_TWAI_RECOVERING;
            if (twai_initiate_recovery() != ESP_OK) {
                ++g_bt_main_status.rx_driver_errors;
                g_bt_main_status.state = BT_MAIN_TWAI_RECOVERY_FAILED;
            }
        }
        if ((alerts & TWAI_ALERT_BUS_RECOVERED) != 0u) {
            ++g_bt_main_status.bus_recovered_events;
            if (twai_start() == ESP_OK) {
                g_bt_main_status.state = BT_MAIN_TWAI_RUNNING;
            } else {
                ++g_bt_main_status.rx_driver_errors;
                g_bt_main_status.state = BT_MAIN_TWAI_RECOVERY_FAILED;
            }
        }
    }
}

static void twai_receive_task(void *)
{
    for (;;) {
        twai_message_t message = {};

        handle_twai_alerts();
        const esp_err_t result = twai_receive(&message, pdMS_TO_TICKS(20));
        if (result == ESP_ERR_TIMEOUT) {
            continue;
        }
        if ((result == ESP_ERR_INVALID_STATE) &&
            (g_bt_main_status.state == BT_MAIN_TWAI_RECOVERING)) {
            continue;
        }
        if (result != ESP_OK) {
            ++g_bt_main_status.rx_driver_errors;
            continue;
        }

        ++g_bt_main_status.rx_total;
        g_bt_main_status.last_can_id = message.identifier;
        if (message.extd || message.rtr || (message.data_length_code != BT_CAN_FRAME_LENGTH)) {
            ++g_bt_main_status.rx_invalid_format;
            continue;
        }

        bt_can_frame_t frame = {};
        frame.id = static_cast<uint16_t>(message.identifier);
        frame.length = message.data_length_code;
        for (size_t index = 0; index < BT_CAN_FRAME_LENGTH; ++index) {
            frame.data[index] = message.data[index];
        }

        bt_can_route_t route = {};
        if (bt_can_decode_id(frame.id, &route) == BT_CAN_OK) {
            ++g_bt_main_status.rx_known_id;
        } else {
            ++g_bt_main_status.rx_unknown_id;
            continue;
        }

        if ((s_application_rx_queue == nullptr) ||
            (xQueueSend(s_application_rx_queue, &frame, 0u) != pdPASS)) {
            ++g_bt_main_status.rx_app_queue_full;
        }
    }
}
#endif

bool bt_start_twai_transport(void)
{
#if !BT_TWAI_PINS_VERIFIED
    return false;
#else
    s_application_rx_queue = xQueueCreate(256u, sizeof(bt_can_frame_t));
    if (s_application_rx_queue == nullptr) {
        g_bt_main_status.state = BT_MAIN_RX_QUEUE_CREATE_FAILED;
        return false;
    }

    /* Put TXD in the recessive state before connecting it to the TWAI driver. */
    digitalWrite(BT_TWAI_TX_GPIO, HIGH);
    pinMode(BT_TWAI_TX_GPIO, OUTPUT);

    twai_general_config_t general = TWAI_GENERAL_CONFIG_DEFAULT(
        static_cast<gpio_num_t>(BT_TWAI_TX_GPIO),
        static_cast<gpio_num_t>(BT_TWAI_RX_GPIO),
        TWAI_MODE_NORMAL);
    general.tx_queue_len = 32u;
    general.rx_queue_len = 128u;
    general.alerts_enabled = TWAI_ALERT_BUS_OFF | TWAI_ALERT_BUS_RECOVERED |
                             TWAI_ALERT_ERR_PASS | TWAI_ALERT_RX_QUEUE_FULL;

    const twai_timing_config_t timing = TWAI_TIMING_CONFIG_1MBITS();
    const twai_filter_config_t filter = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    if (twai_driver_install(&general, &timing, &filter) != ESP_OK) {
        g_bt_main_status.state = BT_MAIN_TWAI_INSTALL_FAILED;
        vQueueDelete(s_application_rx_queue);
        s_application_rx_queue = nullptr;
        return false;
    }
    if (twai_start() != ESP_OK) {
        g_bt_main_status.state = BT_MAIN_TWAI_START_FAILED;
        twai_driver_uninstall();
        vQueueDelete(s_application_rx_queue);
        s_application_rx_queue = nullptr;
        return false;
    }

    BaseType_t created = xTaskCreatePinnedToCore(twai_receive_task, "bt_can_rx", 4096u,
                                                 nullptr, 20u, nullptr, 0);
    if (created != pdPASS) {
        g_bt_main_status.state = BT_MAIN_TASK_CREATE_FAILED;
        twai_stop();
        twai_driver_uninstall();
        vQueueDelete(s_application_rx_queue);
        s_application_rx_queue = nullptr;
        return false;
    }

    g_bt_main_status.state = BT_MAIN_TWAI_RUNNING;
    return true;
#endif
}

bool bt_twai_receive_frame(bt_can_frame_t *frame)
{
#if !BT_TWAI_PINS_VERIFIED
    (void)frame;
    return false;
#else
    if ((frame == nullptr) || (s_application_rx_queue == nullptr)) {
        return false;
    }
    return xQueueReceive(s_application_rx_queue, frame, 0u) == pdPASS;
#endif
}

bool bt_twai_transmit_frame(const bt_can_frame_t *frame)
{
#if !BT_TWAI_PINS_VERIFIED
    (void)frame;
    return false;
#else
    twai_message_t message = {};

    if ((frame == nullptr) || (frame->id > BT_CAN_MAX_STANDARD_ID) ||
        (frame->length != BT_CAN_FRAME_LENGTH) ||
        (g_bt_main_status.state != BT_MAIN_TWAI_RUNNING)) {
        ++g_bt_main_status.tx_errors;
        return false;
    }

    message.identifier = frame->id;
    message.data_length_code = frame->length;
    for (size_t index = 0; index < BT_CAN_FRAME_LENGTH; ++index) {
        message.data[index] = frame->data[index];
    }
    if (twai_transmit(&message, pdMS_TO_TICKS(2)) != ESP_OK) {
        ++g_bt_main_status.tx_errors;
        return false;
    }
    ++g_bt_main_status.tx_total;
    return true;
#endif
}
