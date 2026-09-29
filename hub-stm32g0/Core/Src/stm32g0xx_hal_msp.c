#include "stm32g0xx_hal.h"

void HAL_MspInit(void)
{
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_PWR_CLK_ENABLE();

    HAL_NVIC_SetPriority(PendSV_IRQn, 3U, 0U);

    /* Do not change the default SWD mapping or configure PA13/PA14. */
}
