#include "hub_transport.h"

#include <string.h>

#define BT_HUB_UART_BAUD 3000000UL
#define BT_HUB_FDCAN_RECOVERY_DELAY_MS 100UL

FDCAN_HandleTypeDef hfdcan1;
UART_HandleTypeDef huart1;
UART_HandleTypeDef huart2;
UART_HandleTypeDef huart3;
DMA_HandleTypeDef hdma_usart1_rx;
DMA_HandleTypeDef hdma_usart2_rx;
DMA_HandleTypeDef hdma_usart3_rx;
TIM_HandleTypeDef htim2;

volatile uint32_t g_bt_fdcan_rx_lost;
volatile uint32_t g_bt_fdcan_bus_off_events;
volatile uint32_t g_bt_fdcan_recovered_events;
volatile uint32_t g_bt_fdcan_error_passive_events;

static bt_hub_can_rx_item_t g_can_rx_queue[BT_HUB_CAN_RX_QUEUE_CAPACITY];
static volatile uint8_t g_can_rx_head;
static volatile uint8_t g_can_rx_tail;
static volatile uint8_t g_can_rx_count;
static volatile bool g_can_bus_off;
static uint32_t g_can_recovery_due_ms;

static uint8_t g_uart_rx_buffer[BT_BNO_PORT_COUNT][BT_BNO_UART_DMA_BUFFER_SIZE];
static volatile uint32_t g_uart_dma_wraps[BT_BNO_PORT_COUNT];
static uint32_t g_uart_rx_consumed[BT_BNO_PORT_COUNT];
static bt_bno_port_t *g_bno_ports;

static UART_HandleTypeDef *bt_uart_handle(uint8_t port_id)
{
    if (port_id == 0U) {
        return &huart1;
    }
    if (port_id == 1U) {
        return &huart2;
    }
    if (port_id == 2U) {
        return &huart3;
    }
    return NULL;
}

static DMA_HandleTypeDef *bt_uart_dma_handle(uint8_t port_id)
{
    UART_HandleTypeDef *uart = bt_uart_handle(port_id);

    return (uart != NULL) ? uart->hdmarx : NULL;
}

static bool bt_timer_init(void)
{
    htim2.Instance = TIM2;
    htim2.Init.Prescaler = 47U;
    htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim2.Init.Period = UINT32_MAX;
    htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    return (HAL_TIM_Base_Init(&htim2) == HAL_OK) &&
           (HAL_TIM_Base_Start(&htim2) == HAL_OK);
}

static bool bt_uart_init_one(UART_HandleTypeDef *uart, USART_TypeDef *instance)
{
    uart->Instance = instance;
    uart->Init.BaudRate = BT_HUB_UART_BAUD;
    uart->Init.WordLength = UART_WORDLENGTH_8B;
    uart->Init.StopBits = UART_STOPBITS_1;
    uart->Init.Parity = UART_PARITY_NONE;
    uart->Init.Mode = UART_MODE_TX_RX;
    uart->Init.HwFlowCtl = UART_HWCONTROL_NONE;
    uart->Init.OverSampling = UART_OVERSAMPLING_16;
    uart->Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    uart->Init.ClockPrescaler = UART_PRESCALER_DIV1;
    uart->AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
    return HAL_UART_Init(uart) == HAL_OK;
}

static bool bt_uarts_init(void)
{
    uint8_t port_id;

    if (!bt_uart_init_one(&huart1, USART1) ||
        !bt_uart_init_one(&huart2, USART2) ||
        !bt_uart_init_one(&huart3, USART3)) {
        return false;
    }
    for (port_id = 0U; port_id < BT_BNO_PORT_COUNT; ++port_id) {
        UART_HandleTypeDef *uart = bt_uart_handle(port_id);

        if ((uart == NULL) ||
            (HAL_UART_Receive_DMA(uart, g_uart_rx_buffer[port_id],
                                  BT_BNO_UART_DMA_BUFFER_SIZE) != HAL_OK)) {
            return false;
        }
        __HAL_DMA_DISABLE_IT(uart->hdmarx, DMA_IT_HT);
    }
    return true;
}

static bool bt_fdcan_init(void)
{
    FDCAN_FilterTypeDef filter = {0};

    hfdcan1.Instance = FDCAN1;
    hfdcan1.Init.ClockDivider = FDCAN_CLOCK_DIV1;
    hfdcan1.Init.FrameFormat = FDCAN_FRAME_CLASSIC;
    hfdcan1.Init.Mode = FDCAN_MODE_NORMAL;
    hfdcan1.Init.AutoRetransmission = ENABLE;
    hfdcan1.Init.TransmitPause = DISABLE;
    hfdcan1.Init.ProtocolException = DISABLE;
    hfdcan1.Init.NominalPrescaler = 3U;
    hfdcan1.Init.NominalSyncJumpWidth = 2U;
    hfdcan1.Init.NominalTimeSeg1 = 13U;
    hfdcan1.Init.NominalTimeSeg2 = 2U;
    hfdcan1.Init.DataPrescaler = 3U;
    hfdcan1.Init.DataSyncJumpWidth = 2U;
    hfdcan1.Init.DataTimeSeg1 = 13U;
    hfdcan1.Init.DataTimeSeg2 = 2U;
    hfdcan1.Init.StdFiltersNbr = 1U;
    hfdcan1.Init.ExtFiltersNbr = 0U;
    hfdcan1.Init.TxFifoQueueMode = FDCAN_TX_FIFO_OPERATION;
    if (HAL_FDCAN_Init(&hfdcan1) != HAL_OK) {
        return false;
    }

    filter.IdType = FDCAN_STANDARD_ID;
    filter.FilterIndex = 0U;
    filter.FilterType = FDCAN_FILTER_RANGE;
    filter.FilterConfig = FDCAN_FILTER_TO_RXFIFO0;
    filter.FilterID1 = BT_CAN_ID_SYNC;
    filter.FilterID2 = BT_CAN_ID_CONFIG_BASE + BT_CAN_HUB_COUNT - 1U;
    if ((HAL_FDCAN_ConfigFilter(&hfdcan1, &filter) != HAL_OK) ||
        (HAL_FDCAN_ConfigGlobalFilter(&hfdcan1, FDCAN_REJECT, FDCAN_REJECT,
                                      FDCAN_REJECT_REMOTE,
                                      FDCAN_REJECT_REMOTE) != HAL_OK) ||
        (HAL_FDCAN_ActivateNotification(&hfdcan1,
            FDCAN_IT_RX_FIFO0_NEW_MESSAGE | FDCAN_IT_BUS_OFF |
            FDCAN_IT_ERROR_PASSIVE, 0U) != HAL_OK) ||
        (HAL_FDCAN_Start(&hfdcan1) != HAL_OK)) {
        return false;
    }
    return true;
}

bool bt_hub_transport_init(void)
{
    RCC_PeriphCLKInitTypeDef peripheral_clock = {0};

    peripheral_clock.PeriphClockSelection = RCC_PERIPHCLK_USART1 |
                                             RCC_PERIPHCLK_USART2 |
                                             RCC_PERIPHCLK_USART3 |
                                             RCC_PERIPHCLK_FDCAN;
    peripheral_clock.Usart1ClockSelection = RCC_USART1CLKSOURCE_PCLK1;
    peripheral_clock.Usart2ClockSelection = RCC_USART2CLKSOURCE_PCLK1;
    peripheral_clock.Usart3ClockSelection = RCC_USART3CLKSOURCE_PCLK1;
    peripheral_clock.FdcanClockSelection = RCC_FDCANCLKSOURCE_PCLK1;
    if (HAL_RCCEx_PeriphCLKConfig(&peripheral_clock) != HAL_OK) {
        return false;
    }
    return bt_timer_init() && bt_uarts_init() && bt_fdcan_init();
}

uint32_t bt_hub_time_us(void)
{
    return __HAL_TIM_GET_COUNTER(&htim2);
}

bool bt_hub_can_receive(bt_hub_can_rx_item_t *item)
{
    uint32_t interrupt_state;

    if (item == NULL) {
        return false;
    }
    interrupt_state = __get_PRIMASK();
    __disable_irq();
    if (g_can_rx_count == 0U) {
        if (interrupt_state == 0U) {
            __enable_irq();
        }
        return false;
    }
    *item = g_can_rx_queue[g_can_rx_head];
    g_can_rx_head = (uint8_t)((g_can_rx_head + 1U) %
                              BT_HUB_CAN_RX_QUEUE_CAPACITY);
    --g_can_rx_count;
    if (interrupt_state == 0U) {
        __enable_irq();
    }
    return true;
}

bool bt_hub_can_transmit(const bt_can_frame_t *frame)
{
    FDCAN_TxHeaderTypeDef header = {0};

    if ((frame == NULL) || (frame->length != BT_CAN_FRAME_LENGTH) ||
        (frame->id > BT_CAN_MAX_STANDARD_ID) || g_can_bus_off ||
        (HAL_FDCAN_GetTxFifoFreeLevel(&hfdcan1) == 0U)) {
        return false;
    }
    header.Identifier = frame->id;
    header.IdType = FDCAN_STANDARD_ID;
    header.TxFrameType = FDCAN_DATA_FRAME;
    header.DataLength = FDCAN_DLC_BYTES_8;
    header.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
    header.BitRateSwitch = FDCAN_BRS_OFF;
    header.FDFormat = FDCAN_CLASSIC_CAN;
    header.TxEventFifoControl = FDCAN_NO_TX_EVENTS;
    header.MessageMarker = 0U;
    return HAL_FDCAN_AddMessageToTxFifoQ(&hfdcan1, &header,
                                         (uint8_t *)frame->data) == HAL_OK;
}

bool bt_hub_can_tx_idle(void)
{
    return !g_can_bus_off &&
           (HAL_FDCAN_IsTxBufferMessagePending(
                &hfdcan1, FDCAN_TX_BUFFER0 | FDCAN_TX_BUFFER1 |
                              FDCAN_TX_BUFFER2) == 0U);
}

void bt_hub_can_service_recovery(uint32_t now_ms)
{
    if (g_can_bus_off &&
        ((int32_t)(now_ms - g_can_recovery_due_ms) >= 0)) {
        (void)HAL_FDCAN_Stop(&hfdcan1);
        if (HAL_FDCAN_Start(&hfdcan1) == HAL_OK) {
            g_can_bus_off = false;
            ++g_bt_fdcan_recovered_events;
        } else {
            g_can_recovery_due_ms = now_ms + BT_HUB_FDCAN_RECOVERY_DELAY_MS;
        }
    }
}

static void bt_hub_delay_us(uint32_t delay_us)
{
    const uint32_t started = bt_hub_time_us();

    while ((uint32_t)(bt_hub_time_us() - started) < delay_us) {
    }
}

static bool bt_i2c_wait_scl_high(GPIO_TypeDef *gpio, uint16_t scl_pin)
{
    uint32_t waited_us;

    for (waited_us = 0U; waited_us < 100U; ++waited_us) {
        if (HAL_GPIO_ReadPin(gpio, scl_pin) == GPIO_PIN_SET) {
            return true;
        }
        bt_hub_delay_us(1U);
    }
    return false;
}

static void bt_i2c_set(GPIO_TypeDef *gpio, uint16_t pin, bool high)
{
    HAL_GPIO_WritePin(gpio, pin, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static bool bt_i2c_start(GPIO_TypeDef *gpio,
                         uint16_t scl_pin,
                         uint16_t sda_pin)
{
    bt_i2c_set(gpio, sda_pin, true);
    bt_i2c_set(gpio, scl_pin, true);
    bt_hub_delay_us(5U);
    if (!bt_i2c_wait_scl_high(gpio, scl_pin) ||
        (HAL_GPIO_ReadPin(gpio, sda_pin) != GPIO_PIN_SET)) {
        return false;
    }
    bt_i2c_set(gpio, sda_pin, false);
    bt_hub_delay_us(5U);
    bt_i2c_set(gpio, scl_pin, false);
    bt_hub_delay_us(5U);
    return true;
}

static void bt_i2c_stop(GPIO_TypeDef *gpio,
                        uint16_t scl_pin,
                        uint16_t sda_pin)
{
    bt_i2c_set(gpio, sda_pin, false);
    bt_hub_delay_us(5U);
    bt_i2c_set(gpio, scl_pin, true);
    (void)bt_i2c_wait_scl_high(gpio, scl_pin);
    bt_hub_delay_us(5U);
    bt_i2c_set(gpio, sda_pin, true);
    bt_hub_delay_us(5U);
}

static bool bt_i2c_write_byte(GPIO_TypeDef *gpio,
                              uint16_t scl_pin,
                              uint16_t sda_pin,
                              uint8_t value)
{
    uint8_t bit;
    bool acknowledged;

    for (bit = 0U; bit < 8U; ++bit) {
        bt_i2c_set(gpio, sda_pin, (value & 0x80U) != 0U);
        bt_hub_delay_us(3U);
        bt_i2c_set(gpio, scl_pin, true);
        if (!bt_i2c_wait_scl_high(gpio, scl_pin)) {
            bt_i2c_set(gpio, scl_pin, false);
            return false;
        }
        bt_hub_delay_us(5U);
        bt_i2c_set(gpio, scl_pin, false);
        bt_hub_delay_us(3U);
        value <<= 1U;
    }
    bt_i2c_set(gpio, sda_pin, true);
    bt_hub_delay_us(3U);
    bt_i2c_set(gpio, scl_pin, true);
    if (!bt_i2c_wait_scl_high(gpio, scl_pin)) {
        bt_i2c_set(gpio, scl_pin, false);
        return false;
    }
    bt_hub_delay_us(5U);
    acknowledged = HAL_GPIO_ReadPin(gpio, sda_pin) == GPIO_PIN_RESET;
    bt_i2c_set(gpio, scl_pin, false);
    bt_hub_delay_us(3U);
    return acknowledged;
}

static bool bt_i2c_probe_address(GPIO_TypeDef *gpio,
                                 uint16_t scl_pin,
                                 uint16_t sda_pin,
                                 uint8_t address)
{
    bool acknowledged;

    if (!bt_i2c_start(gpio, scl_pin, sda_pin)) {
        return false;
    }
    acknowledged = bt_i2c_write_byte(gpio, scl_pin, sda_pin,
                                     (uint8_t)(address << 1U));
    bt_i2c_stop(gpio, scl_pin, sda_pin);
    return acknowledged;
}

uint8_t bt_hub_uart_probe_i2c_mode(uint8_t port_id)
{
    static const uint8_t addresses[] = {0x4AU, 0x4BU, 0x28U, 0x29U};
    UART_HandleTypeDef *uart = bt_uart_handle(port_id);
    GPIO_TypeDef *gpio;
    GPIO_InitTypeDef pins = {0};
    uint16_t scl_pin;
    uint16_t sda_pin;
    uint32_t alternate;
    uint8_t result = 0xFFU;
    uint8_t index;

    if (uart == NULL) {
        return result;
    }
    if (port_id == 0U) {
        gpio = GPIOB;
        scl_pin = GPIO_PIN_6;
        sda_pin = GPIO_PIN_7;
        alternate = GPIO_AF0_USART1;
    } else if (port_id == 1U) {
        gpio = GPIOA;
        scl_pin = GPIO_PIN_2;
        sda_pin = GPIO_PIN_3;
        alternate = GPIO_AF1_USART2;
    } else {
        gpio = GPIOB;
        scl_pin = GPIO_PIN_10;
        sda_pin = GPIO_PIN_11;
        alternate = GPIO_AF4_USART3;
    }

    (void)HAL_UART_AbortReceive(uart);
    __HAL_UART_DISABLE(uart);
    bt_i2c_set(gpio, (uint16_t)(scl_pin | sda_pin), true);
    pins.Pin = (uint32_t)scl_pin | sda_pin;
    pins.Mode = GPIO_MODE_OUTPUT_OD;
    pins.Pull = GPIO_NOPULL;
    pins.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(gpio, &pins);
    bt_hub_delay_us(20U);

    if ((HAL_GPIO_ReadPin(gpio, scl_pin) != GPIO_PIN_SET) ||
        (HAL_GPIO_ReadPin(gpio, sda_pin) != GPIO_PIN_SET)) {
        result = 0xFEU;
    } else {
        for (index = 0U; index < sizeof(addresses); ++index) {
            if (bt_i2c_probe_address(gpio, scl_pin, sda_pin,
                                     addresses[index])) {
                result = addresses[index];
                break;
            }
        }
    }

    bt_i2c_set(gpio, (uint16_t)(scl_pin | sda_pin), true);
    pins.Mode = GPIO_MODE_AF_PP;
    pins.Alternate = alternate;
    HAL_GPIO_Init(gpio, &pins);
    uart->ErrorCode = HAL_UART_ERROR_NONE;
    __HAL_UART_ENABLE(uart);
    g_uart_dma_wraps[port_id] = 0U;
    g_uart_rx_consumed[port_id] = 0U;
    if (HAL_UART_Receive_DMA(uart, g_uart_rx_buffer[port_id],
                             BT_BNO_UART_DMA_BUFFER_SIZE) == HAL_OK) {
        __HAL_DMA_DISABLE_IT(uart->hdmarx, DMA_IT_HT);
    }
    return result;
}

bool bt_hub_uart_write(uint8_t port_id,
                       const uint8_t *bytes,
                       size_t length,
                       void *context)
{
    UART_HandleTypeDef *uart = bt_uart_handle(port_id);
    size_t index;

    (void)context;
    if ((uart == NULL) || ((bytes == NULL) && (length != 0U))) {
        return false;
    }
    for (index = 0U; index < length; ++index) {
        if (HAL_UART_Transmit(uart, (uint8_t *)&bytes[index], 1U, 2U) != HAL_OK) {
            return false;
        }
        if ((index + 1U) < length) {
            bt_hub_delay_us(BT_BNO_HOST_BYTE_GAP_US);
        }
    }
    return true;
}

void bt_hub_uart_service_dma(bt_bno_port_t ports[BT_BNO_PORT_COUNT],
                             uint32_t now_ms)
{
    uint8_t port_id;

    if (ports == NULL) {
        return;
    }
    g_bno_ports = ports;
    for (port_id = 0U; port_id < BT_BNO_PORT_COUNT; ++port_id) {
        DMA_HandleTypeDef *dma = bt_uart_dma_handle(port_id);
        uint32_t interrupt_state;
        uint32_t wraps;
        uint16_t current;
        uint32_t produced;
        uint32_t available;
        const uint32_t arrival_time_us = bt_hub_time_us();

        if (dma == NULL) {
            continue;
        }
        interrupt_state = __get_PRIMASK();
        __disable_irq();
        wraps = g_uart_dma_wraps[port_id];
        current = (uint16_t)(BT_BNO_UART_DMA_BUFFER_SIZE -
                             __HAL_DMA_GET_COUNTER(dma));
        if (interrupt_state == 0U) {
            __enable_irq();
        }
        produced = wraps * BT_BNO_UART_DMA_BUFFER_SIZE + current;
        if (produced < g_uart_rx_consumed[port_id]) {
            continue;
        }
        available = produced - g_uart_rx_consumed[port_id];
        if (available > BT_BNO_UART_DMA_BUFFER_SIZE) {
            bt_bno_port_note_uart_error(&ports[port_id]);
            g_uart_rx_consumed[port_id] =
                produced - BT_BNO_UART_DMA_BUFFER_SIZE;
            available = BT_BNO_UART_DMA_BUFFER_SIZE;
        }
        while (available != 0U) {
            const uint16_t offset = (uint16_t)(g_uart_rx_consumed[port_id] %
                                                BT_BNO_UART_DMA_BUFFER_SIZE);
            uint32_t chunk = BT_BNO_UART_DMA_BUFFER_SIZE - offset;
            uint32_t after_chunk;
            uint32_t segment_last_us;

            if (chunk > available) {
                chunk = available;
            }
            after_chunk = available - chunk;
            segment_last_us = arrival_time_us - (after_chunk * 10U) / 3U;
            bt_bno_port_feed(&ports[port_id],
                             &g_uart_rx_buffer[port_id][offset], chunk,
                             segment_last_us, now_ms);
            g_uart_rx_consumed[port_id] += chunk;
            available -= chunk;
        }
    }
}

void HAL_FDCAN_RxFifo0Callback(FDCAN_HandleTypeDef *fdcan,
                               uint32_t notifications)
{
    FDCAN_RxHeaderTypeDef header;
    uint8_t data[BT_CAN_FRAME_LENGTH];

    if ((fdcan != &hfdcan1) ||
        ((notifications & FDCAN_IT_RX_FIFO0_NEW_MESSAGE) == 0U)) {
        return;
    }
    while (HAL_FDCAN_GetRxFifoFillLevel(fdcan, FDCAN_RX_FIFO0) != 0U) {
        const uint32_t captured_time_us = bt_hub_time_us();

        if (HAL_FDCAN_GetRxMessage(fdcan, FDCAN_RX_FIFO0, &header, data) != HAL_OK) {
            ++g_bt_fdcan_rx_lost;
            return;
        }
        if ((header.IdType != FDCAN_STANDARD_ID) ||
            (header.RxFrameType != FDCAN_DATA_FRAME) ||
            (header.DataLength != FDCAN_DLC_BYTES_8) ||
            (header.FDFormat != FDCAN_CLASSIC_CAN)) {
            ++g_bt_fdcan_rx_lost;
            continue;
        }
        if (g_can_rx_count >= BT_HUB_CAN_RX_QUEUE_CAPACITY) {
            ++g_bt_fdcan_rx_lost;
            continue;
        }
        g_can_rx_queue[g_can_rx_tail].frame.id = (uint16_t)header.Identifier;
        g_can_rx_queue[g_can_rx_tail].frame.length = BT_CAN_FRAME_LENGTH;
        memcpy(g_can_rx_queue[g_can_rx_tail].frame.data, data,
               BT_CAN_FRAME_LENGTH);
        g_can_rx_queue[g_can_rx_tail].receive_local_us = captured_time_us;
        __DMB();
        g_can_rx_tail = (uint8_t)((g_can_rx_tail + 1U) %
                                  BT_HUB_CAN_RX_QUEUE_CAPACITY);
        ++g_can_rx_count;
    }
}

void HAL_FDCAN_ErrorStatusCallback(FDCAN_HandleTypeDef *fdcan,
                                   uint32_t notifications)
{
    if (fdcan != &hfdcan1) {
        return;
    }
    if ((notifications & FDCAN_IT_BUS_OFF) != 0U) {
        g_can_bus_off = true;
        g_can_recovery_due_ms = HAL_GetTick() + BT_HUB_FDCAN_RECOVERY_DELAY_MS;
        ++g_bt_fdcan_bus_off_events;
    }
    if ((notifications & FDCAN_IT_ERROR_PASSIVE) != 0U) {
        ++g_bt_fdcan_error_passive_events;
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    uint8_t port_id;

    for (port_id = 0U; port_id < BT_BNO_PORT_COUNT; ++port_id) {
        if (uart == bt_uart_handle(port_id)) {
            if (g_bno_ports != NULL) {
                bt_bno_port_note_uart_error(&g_bno_ports[port_id]);
            }
            (void)HAL_UART_AbortReceive(uart);
            g_uart_dma_wraps[port_id] = 0U;
            g_uart_rx_consumed[port_id] = 0U;
            if (HAL_UART_Receive_DMA(uart, g_uart_rx_buffer[port_id],
                                     BT_BNO_UART_DMA_BUFFER_SIZE) == HAL_OK) {
                __HAL_DMA_DISABLE_IT(uart->hdmarx, DMA_IT_HT);
            }
            break;
        }
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
    uint8_t port_id;

    for (port_id = 0U; port_id < BT_BNO_PORT_COUNT; ++port_id) {
        if (uart == bt_uart_handle(port_id)) {
            ++g_uart_dma_wraps[port_id];
            break;
        }
    }
}
