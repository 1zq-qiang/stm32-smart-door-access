/**
 * sw_uart.c —— 软件串口（仅 TX），GPIO 模拟 UART 发送，8N1
 *
 * 用普通 IO 逐位翻转实现 UART 发送：起始位(低) + 8 数据位(低位先发) + 停止位(高)。
 * 空闲保持高电平。位宽用 Delay_us() 产生，波特率在 SW_UART_Init() 里换算。
 *
 * 引脚选择：PB14（本工程里 PA0~PA7 键盘、PA9/PA10 人脸、PB6/PB7 OLED、
 * PB8 舵机、PB10/PB11 WiFi、PB12 蜂鸣器、PB13 继电器、PB1 ESP RST 都已占用，
 * PB14 空闲）。要换脚改下面 3 个宏即可。
 */
#include "stm32f10x.h"
#include "delay.h"
#include "sw_uart.h"

/* ---- 可调：软件串口 TX 引脚 ---- */
#define SW_TX_PORT      GPIOB
#define SW_TX_CLK       RCC_APB2Periph_GPIOB
#define SW_TX_PIN       GPIO_Pin_14

static uint32_t s_bit_us = 104U;   /* 1 位时长(us)，默认 9600 ≈ 104us */

void SW_UART_Init(uint32_t baud)
{
	GPIO_InitTypeDef gpio;

	if (baud == 0U)
	{
		baud = 9600U;
	}
	s_bit_us = 1000000UL / baud;   /* 9600 -> 104us, 115200 -> 8us */

	RCC_APB2PeriphClockCmd(SW_TX_CLK, ENABLE);

	gpio.GPIO_Pin   = SW_TX_PIN;
	gpio.GPIO_Mode  = GPIO_Mode_Out_PP;
	gpio.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(SW_TX_PORT, &gpio);

	GPIO_SetBits(SW_TX_PORT, SW_TX_PIN);   /* 空闲高电平 */
}

void SW_UART_SendByte(uint8_t b)
{
	uint8_t i;

	GPIO_ResetBits(SW_TX_PORT, SW_TX_PIN);   /* 起始位 */
	Delay_us(s_bit_us);

	for (i = 0U; i < 8U; i++)
	{
		if ((b & (uint8_t)(1U << i)) != 0U)
		{
			GPIO_SetBits(SW_TX_PORT, SW_TX_PIN);
		}
		else
		{
			GPIO_ResetBits(SW_TX_PORT, SW_TX_PIN);
		}
		Delay_us(s_bit_us);
	}

	GPIO_SetBits(SW_TX_PORT, SW_TX_PIN);     /* 停止位 */
	Delay_us(s_bit_us);
}

void SW_UART_SendBuf(const uint8_t *buf, uint16_t len)
{
	uint16_t i;

	if (buf == 0)
	{
		return;
	}
	for (i = 0U; i < len; i++)
	{
		SW_UART_SendByte(buf[i]);
	}
}
