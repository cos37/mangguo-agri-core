#include "Board_Led.h"
#include "main.h"

// 不新建 FreeRTOS 任务（当前 heap 已被 malloc failed hook 证明很紧）；
// 直接用 PC0/PC1/PC2 的 EXTI 下降沿处理按键，零 heap 占用。
#define BOARD_LED_KEY_DEBOUNCE_MS 60U
#define BOARD_LED_KEY_IRQ_PRIO 7U

static volatile uint8_t s_led_on;
static volatile uint32_t s_last_key_ms;

void Board_Led_Init(void)
{
    GPIO_InitTypeDef gpio = {0};
    uint32_t now = HAL_GetTick();

    // 每次启动默认点亮 LED2；PC13 高=亮。
    Board_Led_Set(1U);

    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_SYSCFG_CLK_ENABLE();

    // KEY1/2/3 低有效；下降沿中断，内部上拉 + 板上 R9/R10/R11。
    gpio.Pin = KEY1_Pin | KEY2_Pin | KEY3_Pin;
    gpio.Mode = GPIO_MODE_IT_FALLING;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOC, &gpio);

    HAL_NVIC_SetPriority(EXTI0_IRQn, BOARD_LED_KEY_IRQ_PRIO, 0U);
    HAL_NVIC_EnableIRQ(EXTI0_IRQn);
    HAL_NVIC_SetPriority(EXTI1_IRQn, BOARD_LED_KEY_IRQ_PRIO, 0U);
    HAL_NVIC_EnableIRQ(EXTI1_IRQn);
    HAL_NVIC_SetPriority(EXTI2_IRQn, BOARD_LED_KEY_IRQ_PRIO, 0U);
    HAL_NVIC_EnableIRQ(EXTI2_IRQn);

    s_last_key_ms = now;
}

void Board_Led_Set(uint8_t on)
{
    s_led_on = (on != 0U) ? 1U : 0U;
    HAL_GPIO_WritePin(LED2_GPIO_Port, LED2_Pin,
                      (s_led_on != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void Board_Led_Toggle(void)
{
    Board_Led_Set((s_led_on != 0U) ? 0U : 1U);
}

uint8_t Board_Led_IsOn(void)
{
    return s_led_on;
}

void EXTI0_IRQHandler(void)
{
    HAL_GPIO_EXTI_IRQHandler(KEY1_Pin);
}

void EXTI1_IRQHandler(void)
{
    HAL_GPIO_EXTI_IRQHandler(KEY2_Pin);
}

void EXTI2_IRQHandler(void)
{
    HAL_GPIO_EXTI_IRQHandler(KEY3_Pin);
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    uint32_t now = HAL_GetTick();

    // 机械按键消抖；同一按键 60ms 内只响应一次。
    if ((now - s_last_key_ms) < BOARD_LED_KEY_DEBOUNCE_MS)
    {
        return;
    }
    if (GPIO_Pin == KEY1_Pin)
    {
        s_last_key_ms = now;
        Board_Led_Toggle();   // KEY1：切换
    }
    else if (GPIO_Pin == KEY2_Pin)
    {
        s_last_key_ms = now;
        Board_Led_Set(1U);    // KEY2：亮
    }
    else if (GPIO_Pin == KEY3_Pin)
    {
        s_last_key_ms = now;
        Board_Led_Set(0U);    // KEY3：灭
    }
    else
    {
        // 其它 EXTI 线不处理
    }
}
