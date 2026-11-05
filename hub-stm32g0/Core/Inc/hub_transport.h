#ifndef BREATHTRACK_HUB_TRANSPORT_H
#define BREATHTRACK_HUB_TRANSPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bno_shtp.h"
#include "breathtrack_can.h"
#include "stm32g0xx_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BT_HUB_CAN_RX_QUEUE_CAPACITY 16U

typedef struct {
    bt_can_frame_t frame;
    uint32_t receive_local_us;
} bt_hub_can_rx_item_t;

extern FDCAN_HandleTypeDef hfdcan1;
extern UART_HandleTypeDef huart1;
extern UART_HandleTypeDef huart2;
extern UART_HandleTypeDef huart3;
extern DMA_HandleTypeDef hdma_usart1_rx;
extern DMA_HandleTypeDef hdma_usart2_rx;
extern DMA_HandleTypeDef hdma_usart3_rx;
extern TIM_HandleTypeDef htim2;

bool bt_hub_transport_init(void);
uint32_t bt_hub_time_us(void);
bool bt_hub_can_receive(bt_hub_can_rx_item_t *item);
bool bt_hub_can_transmit(const bt_can_frame_t *frame);
bool bt_hub_can_tx_idle(void);
void bt_hub_can_service_recovery(uint32_t now_ms);
bool bt_hub_uart_write(uint8_t port_id,
                       const uint8_t *bytes,
                       size_t length,
                       void *context);
void bt_hub_uart_service_dma(bt_bno_port_t ports[BT_BNO_PORT_COUNT],
                             uint32_t now_ms);
/* Temporarily releases one UART as open-drain GPIO and performs address-only
 * I2C probes. The UART/DMA configuration is restored before returning. */
uint8_t bt_hub_uart_probe_i2c_mode(uint8_t port_id);

extern volatile uint32_t g_bt_fdcan_rx_lost;
extern volatile uint32_t g_bt_fdcan_bus_off_events;
extern volatile uint32_t g_bt_fdcan_recovered_events;
extern volatile uint32_t g_bt_fdcan_error_passive_events;

#ifdef __cplusplus
}
#endif

#endif
