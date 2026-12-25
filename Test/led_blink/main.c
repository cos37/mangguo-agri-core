/*
 * Mangguo core board bring-up test: blink LED2 on PC13.
 *
 * Hardware (from Docs/HardwarePinout.md):
 *   PC13 -> R13 -> LED2 -> GND, active high (PC13 high = LED on).
 *
 * This is a standalone bare-metal test: no HAL, FreeRTOS, LVGL, SD or CAN
 * initialization. It runs from the reset clock (HSI 16 MHz) so it is
 * independent of the main firmware's clock/SD/LCD setup.
 */
#include "stm32f4xx.h"

#define LED_PIN        13U
#define LED_PORT       GPIOC
#define LED_ON_MS      500U
#define LED_OFF_MS     500U

static void Led_Init(void)
{
    /* Enable GPIOC clock (AHB1). */
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOCEN;

    /* PC13: general-purpose output, push-pull, low speed, no pull-up/down. */
    LED_PORT->MODER &= ~(3UL << (LED_PIN * 2U));
    LED_PORT->MODER |=  (1UL << (LED_PIN * 2U));
    LED_PORT->OTYPER &= ~(1UL << LED_PIN);
    LED_PORT->OSPEEDR &= ~(3UL << (LED_PIN * 2U));
    LED_PORT->PUPDR &= ~(3UL << (LED_PIN * 2U));

    /* Start with LED off. */
    LED_PORT->BSRR = (1UL << (LED_PIN + 16U));
}

static void Led_On(void)
{
    LED_PORT->BSRR = (1UL << LED_PIN);
}

static void Led_Off(void)
{
    LED_PORT->BSRR = (1UL << (LED_PIN + 16U));
}

static void Delay_Ms(uint32_t ms)
{
    /* SysTick counts CPU cycles. SystemCoreClock is set to HSI 16 MHz by
     * SystemInit() before main() is called. */
    SysTick->LOAD = (SystemCoreClock / 1000U) - 1U;
    SysTick->VAL = 0U;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;

    while (ms-- != 0U)
    {
        while ((SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) == 0U)
        {
        }
    }

    SysTick->CTRL = 0U;
}

int main(void)
{
    Led_Init();

    for (;;)
    {
        Led_On();
        Delay_Ms(LED_ON_MS);
        Led_Off();
        Delay_Ms(LED_OFF_MS);
    }
}
