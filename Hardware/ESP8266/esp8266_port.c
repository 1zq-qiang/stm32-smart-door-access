#include "esp8266_port.h"
#include "stm32f10x.h"

/*
 * 门锁工程的 millis() 实现 —— 用 TIM2 做 1 ms 时基中断。
 *
 * 为什么不用 SysTick：本工程 Hardware/delay.c 用「轮询 SysTick COUNTFLAG」
 * 的方式实现 Delay_us/Delay_ms，且每次调用都重写 SysTick->LOAD/CTRL。
 * 若在 SysTick 中断里累加 millis 会被破坏，时基不准。
 * 所以另起 TIM2（APB1，定时器时钟 72 MHz），完全独立，不影响现有延时。
 *
 * TIM2：预分频 7200-1 -> 10 kHz；重装载 10-1 -> 1 ms 溢出中断。
 */

static volatile uint32_t s_esp_ms_ticks = 0U;

void ESP8266_Tick_Init(void)
{
    TIM_TimeBaseInitTypeDef tim;
    NVIC_InitTypeDef nvic;

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);

    tim.TIM_Prescaler     = 7200 - 1;   /* 72MHz / 7200 = 10kHz */
    tim.TIM_Period        = 10 - 1;     /* 10kHz / 10 = 1kHz -> 1ms */
    tim.TIM_ClockDivision = TIM_CKD_DIV1;
    tim.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM2, &tim);

    TIM_ITConfig(TIM2, TIM_IT_Update, ENABLE);
    TIM_Cmd(TIM2, ENABLE);

    nvic.NVIC_IRQChannel                   = TIM2_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 2U;
    nvic.NVIC_IRQChannelSubPriority        = 0U;
    nvic.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&nvic);
}

/* TIM2 更新中断：每 1 ms 一次 */
void TIM2_IRQHandler(void)
{
    if (TIM_GetITStatus(TIM2, TIM_IT_Update) != RESET)
    {
        s_esp_ms_ticks++;
        TIM_ClearITPendingBit(TIM2, TIM_IT_Update);
    }
}

uint32_t millis(void)
{
    return s_esp_ms_ticks;
}
