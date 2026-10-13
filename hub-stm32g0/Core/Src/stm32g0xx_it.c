#include "hub_transport.h"

void SysTick_Handler(void)
{
    HAL_IncTick();
}

void DMA1_Channel1_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_usart1_rx);
}

void DMA1_Channel2_3_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_usart2_rx);
    HAL_DMA_IRQHandler(&hdma_usart3_rx);
}

void USART1_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart1);
}

void USART2_LPUART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart2);
}

void USART3_4_5_6_LPUART1_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart3);
}

void TIM16_FDCAN_IT0_IRQHandler(void)
{
    HAL_FDCAN_IRQHandler(&hfdcan1);
}

void TIM17_FDCAN_IT1_IRQHandler(void)
{
    HAL_FDCAN_IRQHandler(&hfdcan1);
}
