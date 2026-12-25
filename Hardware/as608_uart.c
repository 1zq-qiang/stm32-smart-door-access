/**
 * as608_uart.c —— AS608 指纹模块专用软件串口（TX + RX）
 *
 * TX：普通 IO 逐位翻转，8N1，阻塞发送（57600 下 1 字节约 0.17ms）。
 * RX：EXTI 下降沿捕获起始位 -> TIM3 比较中断在第 0.5/1.5/... 位时刻采样，
 *     收满 8 位存进环形缓冲。全程中断完成，主循环即使 Delay_ms 阻塞也不丢字节。
 *
 * TIM3 资源：APB1，时钟 72MHz，自由运行在 0~65535。
 *   位周期 tick = 72MHz / 57600 = 1250；采样点 = 起始沿 + 半位(625) + n*1250。
 * TIM3 只用于本软件串口，其它模块未占用（TIM2=millis，TIM4=舵机）。
 */
#include "stm32f10x.h"
#include "delay.h"
#include "as608_uart.h"

#define SW_RX_BUF_SIZE      128U
#define TIM3_TICK_BIT       (72000000UL / AS608_BAUD)   /* 1250 @57600 */
#define TIM3_TICK_HALF      (TIM3_TICK_BIT / 2UL)       /* 625 */

/* ---- RX 环形缓冲 ---- */
static volatile uint8_t  s_rx_buf[SW_RX_BUF_SIZE];
static volatile uint16_t s_rx_head = 0U;
static volatile uint16_t s_rx_tail = 0U;

/* ---- 接收状态（中断与主循环共享）---- */
static volatile uint8_t  s_rx_busy  = 0U;   /* 1=正在收一个字节 */
static volatile uint8_t  s_rx_bitidx = 0U;  /* 当前采样到第几位(0~7) */
static volatile uint8_t  s_rx_shift = 0U;   /* 收到的位累加 */
static volatile uint8_t  s_rx_overrun = 0U; /* 缓冲溢出标志 */

static void sw_rx_start(void)
{
	/* 关 EXTI，避免在收一个字节期间被新的下降沿重入 */
	EXTI->IMR &= ~AS608_RX_EXTI_LINE;
	s_rx_busy = 1U;
	s_rx_bitidx = 0U;
	s_rx_shift = 0U;

	/* 第一个采样点：起始沿之后 0.5 位（在起始位中点，之后每位中点） */
	TIM3->CCR1 = TIM3->CNT + TIM3_TICK_HALF;
	TIM3->SR = (uint16_t)~TIM_IT_CC1;         /* 清可能残留的比较标志 */
	TIM3->DIER |= TIM_IT_CC1;                 /* 开 TIM3 比较中断 */
}

void AS608_UART_Init(void)
{
	GPIO_InitTypeDef gpio;
	EXTI_InitTypeDef exti;
	NVIC_InitTypeDef nvic;
	TIM_TimeBaseInitTypeDef tim;
	TIM_OCInitTypeDef oc;

	RCC_APB2PeriphClockCmd(AS608_TX_CLK | AS608_RX_CLK | RCC_APB2Periph_AFIO, ENABLE);
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);

	/* TX：推挽输出，空闲高 */
	gpio.GPIO_Pin   = AS608_TX_PIN;
	gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
	gpio.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(AS608_TX_PORT, &gpio);
	GPIO_SetBits(AS608_TX_PORT, AS608_TX_PIN);

	/* RX：上拉输入，空闲高 */
	gpio.GPIO_Pin   = AS608_RX_PIN;
	gpio.GPIO_Mode  = GPIO_Mode_IPU;
	GPIO_Init(AS608_RX_PORT, &gpio);

	/* EXTI0 下降沿（起始位）*/
	GPIO_EXTILineConfig(AS608_RX_PORT_SOURCE, AS608_RX_PIN_SOURCE);
	exti.EXTI_Line    = AS608_RX_EXTI_LINE;
	exti.EXTI_Mode    = EXTI_Mode_Interrupt;
	exti.EXTI_Trigger = EXTI_Trigger_Falling;
	exti.EXTI_LineCmd = ENABLE;
	EXTI_Init(&exti);
	EXTI->IMR &= ~AS608_RX_EXTI_LINE;   /* 先关，Init 末尾统一开 */

	nvic.NVIC_IRQChannel                   = AS608_RX_EXTI_IRQn;
	nvic.NVIC_IRQChannelPreemptionPriority = 1;
	nvic.NVIC_IRQChannelSubPriority        = 0;
	nvic.NVIC_IRQChannelCmd                = ENABLE;
	NVIC_Init(&nvic);

	/* TIM3：72MHz 自由运行，CH1 比较输出（不接引脚，仅用比较中断）*/
	TIM_DeInit(TIM3);
	tim.TIM_Prescaler     = 0U;          /* 72MHz / 1 = 72MHz */
	tim.TIM_CounterMode   = TIM_CounterMode_Up;
	tim.TIM_Period        = 0xFFFFU;
	tim.TIM_ClockDivision = TIM_CKD_DIV1;
	TIM_TimeBaseInit(TIM3, &tim);

	TIM_OCStructInit(&oc);
	oc.TIM_OCMode      = TIM_OCMode_Toggle;   /* 比较匹配翻转（不用输出脚，仅触发中断）*/
	oc.TIM_OutputState = TIM_OutputState_Disable;
	oc.TIM_Pulse       = 0U;
	TIM_OC1Init(TIM3, &oc);

	TIM3->DIER &= ~TIM_IT_CC1;          /* 比较中断先关，收到起始沿再开 */
	TIM_ClearITPendingBit(TIM3, TIM_IT_CC1);

	nvic.NVIC_IRQChannel                   = TIM3_IRQn;
	nvic.NVIC_IRQChannelPreemptionPriority = 1;
	nvic.NVIC_IRQChannelSubPriority        = 0;
	nvic.NVIC_IRQChannelCmd                = ENABLE;
	NVIC_Init(&nvic);

	TIM_Cmd(TIM3, ENABLE);

	s_rx_head = 0U;
	s_rx_tail = 0U;
	s_rx_busy = 0U;
	s_rx_overrun = 0U;

	EXTI->IMR |= AS608_RX_EXTI_LINE;    /* 使能起始位捕获 */
	EXTI->PR = AS608_RX_EXTI_LINE;      /* 清残留挂起 */
}

/* TIM3 比较中断：每位中点采样一次 */
void TIM3_IRQHandler(void)
{
	if (TIM_GetITStatus(TIM3, TIM_IT_CC1) != RESET)
	{
		TIM_ClearITPendingBit(TIM3, TIM_IT_CC1);

		/* 下一个采样点：再过一个位周期 */
		TIM3->CCR1 += TIM3_TICK_BIT;

		if (GPIO_ReadInputDataBit(AS608_RX_PORT, AS608_RX_PIN) == Bit_SET)
		{
			s_rx_shift |= (uint8_t)(1U << s_rx_bitidx);   /* LSB first */
		}

		s_rx_bitidx++;
		if (s_rx_bitidx >= 8U)
		{
			uint16_t next = (uint16_t)((s_rx_head + 1U) & (SW_RX_BUF_SIZE - 1U));
			if (next != s_rx_tail)
			{
				s_rx_buf[s_rx_head] = s_rx_shift;
				s_rx_head = next;
			}
			else
			{
				s_rx_overrun = 1U;
			}

			TIM3->DIER &= ~TIM_IT_CC1;    /* 关比较中断 */
			s_rx_busy = 0U;
			EXTI->PR = AS608_RX_EXTI_LINE;/* 清掉数据位期间累积的下降沿挂起 */
			EXTI->IMR |= AS608_RX_EXTI_LINE;  /* 重新允许捕获下一起始位 */
		}
	}
}

/* EXTI0：检测起始位下降沿 */
void EXTI0_IRQHandler(void)
{
	if (EXTI_GetITStatus(AS608_RX_EXTI_LINE) != RESET)
	{
		EXTI_ClearITPendingBit(AS608_RX_EXTI_LINE);
		if (s_rx_busy == 0U)
		{
			sw_rx_start();
		}
	}
}

static void sw_tx_byte(uint8_t b)
{
	uint8_t i;
	uint32_t bit_us = 1000000UL / AS608_BAUD;   /* 57600 -> 17us */

	GPIO_ResetBits(AS608_TX_PORT, AS608_TX_PIN);  /* 起始位 */
	Delay_us(bit_us);
	for (i = 0U; i < 8U; i++)
	{
		if ((b & (uint8_t)(1U << i)) != 0U)
		{
			GPIO_SetBits(AS608_TX_PORT, AS608_TX_PIN);
		}
		else
		{
			GPIO_ResetBits(AS608_TX_PORT, AS608_TX_PIN);
		}
		Delay_us(bit_us);
	}
	GPIO_SetBits(AS608_TX_PORT, AS608_TX_PIN);    /* 停止位 */
	Delay_us(bit_us);
}

void AS608_UART_SendBuf(const uint8_t *buf, uint16_t len)
{
	uint16_t i;
	if (buf == 0) return;
	for (i = 0U; i < len; i++)
	{
		sw_tx_byte(buf[i]);
	}
}

uint16_t AS608_UART_Available(void)
{
	uint16_t n;
	if (s_rx_head >= s_rx_tail) n = (uint16_t)(s_rx_head - s_rx_tail);
	else n = (uint16_t)(SW_RX_BUF_SIZE - s_rx_tail + s_rx_head);
	return n;
}

uint8_t AS608_UART_ReadByte(void)
{
	uint8_t d = 0U;
	if (s_rx_head != s_rx_tail)
	{
		d = s_rx_buf[s_rx_tail];
		s_rx_tail = (uint16_t)((s_rx_tail + 1U) & (SW_RX_BUF_SIZE - 1U));
	}
	return d;
}

void AS608_UART_Flush(void)
{
	EXTI->IMR &= ~AS608_RX_EXTI_LINE;
	s_rx_head = 0U;
	s_rx_tail = 0U;
	s_rx_overrun = 0U;
	EXTI->PR = AS608_RX_EXTI_LINE;
	EXTI->IMR |= AS608_RX_EXTI_LINE;
}
