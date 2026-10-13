#include "hub_transport.h"

void HAL_MspInit(void)
{
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_NVIC_SetPriority(PendSV_IRQn, 3U, 0U);

    /* PA13/PA14 retain their reset-state SWD function. */
}

void HAL_TIM_Base_MspInit(TIM_HandleTypeDef *timer)
{
    if (timer->Instance == TIM2) {
        __HAL_RCC_TIM2_CLK_ENABLE();
    }
}

void HAL_FDCAN_MspInit(FDCAN_HandleTypeDef *fdcan)
{
    GPIO_InitTypeDef gpio = {0};

    if (fdcan->Instance != FDCAN1) {
        return;
    }
    __HAL_RCC_FDCAN_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF3_FDCAN1;
    HAL_GPIO_Init(GPIOD, &gpio);

    HAL_NVIC_SetPriority(TIM16_FDCAN_IT0_IRQn, 0U, 0U);
    HAL_NVIC_EnableIRQ(TIM16_FDCAN_IT0_IRQn);
    HAL_NVIC_SetPriority(TIM17_FDCAN_IT1_IRQn, 0U, 0U);
    HAL_NVIC_EnableIRQ(TIM17_FDCAN_IT1_IRQn);
}

static void bt_dma_init(DMA_HandleTypeDef *dma,
                        DMA_Channel_TypeDef *instance,
                        uint32_t request)
{
    dma->Instance = instance;
    dma->Init.Request = request;
    dma->Init.Direction = DMA_PERIPH_TO_MEMORY;
    dma->Init.PeriphInc = DMA_PINC_DISABLE;
    dma->Init.MemInc = DMA_MINC_ENABLE;
    dma->Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    dma->Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    dma->Init.Mode = DMA_CIRCULAR;
    dma->Init.Priority = DMA_PRIORITY_HIGH;
    (void)HAL_DMA_Init(dma);
}

void HAL_UART_MspInit(UART_HandleTypeDef *uart)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_DMA1_CLK_ENABLE();
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

    if (uart->Instance == USART1) {
        __HAL_RCC_USART1_CLK_ENABLE();
        __HAL_RCC_GPIOB_CLK_ENABLE();
        gpio.Pin = GPIO_PIN_6 | GPIO_PIN_7;
        gpio.Alternate = GPIO_AF0_USART1;
        HAL_GPIO_Init(GPIOB, &gpio);
        bt_dma_init(&hdma_usart1_rx, DMA1_Channel1,
                    DMA_REQUEST_USART1_RX);
        __HAL_LINKDMA(uart, hdmarx, hdma_usart1_rx);
        HAL_NVIC_SetPriority(USART1_IRQn, 1U, 0U);
        HAL_NVIC_EnableIRQ(USART1_IRQn);
    } else if (uart->Instance == USART2) {
        __HAL_RCC_USART2_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();
        gpio.Pin = GPIO_PIN_2 | GPIO_PIN_3;
        gpio.Alternate = GPIO_AF1_USART2;
        HAL_GPIO_Init(GPIOA, &gpio);
        bt_dma_init(&hdma_usart2_rx, DMA1_Channel2,
                    DMA_REQUEST_USART2_RX);
        __HAL_LINKDMA(uart, hdmarx, hdma_usart2_rx);
        HAL_NVIC_SetPriority(USART2_LPUART2_IRQn, 1U, 0U);
        HAL_NVIC_EnableIRQ(USART2_LPUART2_IRQn);
    } else if (uart->Instance == USART3) {
        __HAL_RCC_USART3_CLK_ENABLE();
        __HAL_RCC_GPIOB_CLK_ENABLE();
        gpio.Pin = GPIO_PIN_10 | GPIO_PIN_11;
        gpio.Alternate = GPIO_AF4_USART3;
        HAL_GPIO_Init(GPIOB, &gpio);
        bt_dma_init(&hdma_usart3_rx, DMA1_Channel3,
                    DMA_REQUEST_USART3_RX);
        __HAL_LINKDMA(uart, hdmarx, hdma_usart3_rx);
        HAL_NVIC_SetPriority(USART3_4_5_6_LPUART1_IRQn, 1U, 0U);
        HAL_NVIC_EnableIRQ(USART3_4_5_6_LPUART1_IRQn);
    }

    HAL_NVIC_SetPriority(DMA1_Channel1_IRQn, 1U, 0U);
    HAL_NVIC_EnableIRQ(DMA1_Channel1_IRQn);
    HAL_NVIC_SetPriority(DMA1_Channel2_3_IRQn, 1U, 0U);
    HAL_NVIC_EnableIRQ(DMA1_Channel2_3_IRQn);
}
