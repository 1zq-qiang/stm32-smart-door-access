/**
 * delay.c —— 基于 SysTick 的微秒/毫秒延时
 * 说明：SystemCoreClock 在 system_stm32f10x.c 里默认是 72MHz，
 *      这里按 SystemCoreClock 实时计算，改主频也不会错。
 */
#include "stm32f10x.h"
#include "delay.h"

static uint32_t g_FacUs = 0;      /* 1 微秒需要多少个 SysTick 计数 */

void Delay_Init(void)
{
	SysTick_CLKSourceConfig(SysTick_CLKSource_HCLK);   /* SysTick 时钟 = HCLK = 72MHz */
	g_FacUs = SystemCoreClock / 1000000;               /* 72MHz -> 72 */
}

void Delay_us(uint32_t us)
{
	uint32_t tmp;

	if (us == 0) return;

	SysTick->LOAD = us * g_FacUs - 1;   /* 注意：LOAD 只有 24 位，单次 us 不要超过 200000 */
	SysTick->VAL  = 0x00;
	SysTick->CTRL = 0x05;               /* bit0=1 使能, bit1=0 无中断, bit2=1 时钟源 HCLK */

	do
	{
		tmp = SysTick->CTRL;
	} while ((tmp & 0x01) && !(tmp & (1 << 16)));   /* 等 COUNTFLAG 置位 */

	SysTick->CTRL = 0x00;
	SysTick->VAL  = 0x00;
}

void Delay_ms(uint32_t ms)
{
	while (ms--)
	{
		Delay_us(1000);
	}
}
