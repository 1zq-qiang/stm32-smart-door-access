/**
 * servo.c —— 舵机 PWM 驱动（PB8 = TIM4_CH3）
 *
 * 原理：舵机要 50Hz 的 PWM，也就是每 20ms 一个周期，
 *       高电平宽度 0.5ms~2.5ms 对应 0~180 度。
 *
 * 定时器怎么算：
 *   TIM4 挂在 APB1，但定时器时钟是 72MHz
 *   预分频 72 -> 计数频率 1MHz（每 1us 加 1）
 *   周期 20000 -> 20000us = 20ms = 50Hz
 *   比较值 500~2500 -> 0.5ms~2.5ms
 */
#include "stm32f10x.h"
#include "servo.h"

void Servo_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;
	TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
	TIM_OCInitTypeDef TIM_OCInitStructure;

	RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM4, ENABLE);
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

	/* PB8 复用推挽输出，交给 TIM4_CH3 */
	GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin   = SERVO_PIN;
	GPIO_Init(GPIOB, &GPIO_InitStructure);

	/* 时基：1us 计数一下，20ms 一个周期 */
	TIM_TimeBaseStructure.TIM_Prescaler     = 72 - 1;
	TIM_TimeBaseStructure.TIM_Period        = 20000 - 1;
	TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
	TIM_TimeBaseStructure.TIM_CounterMode   = TIM_CounterMode_Up;
	TIM_TimeBaseInit(TIM4, &TIM_TimeBaseStructure);

	/* 通道 3：PWM1 模式，初始给 0 度的脉宽 */
	TIM_OCInitStructure.TIM_OCMode      = TIM_OCMode_PWM1;
	TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;
	TIM_OCInitStructure.TIM_Pulse       = SERVO_MIN_PULSE;
	TIM_OCInitStructure.TIM_OCPolarity  = TIM_OCPolarity_High;
	TIM_OC3Init(TIM4, &TIM_OCInitStructure);

	TIM_OC3PreloadConfig(TIM4, TIM_OCPreload_Enable);
	TIM_ARRPreloadConfig(TIM4, ENABLE);
	TIM_Cmd(TIM4, ENABLE);
}

/**
 * 设置角度 0~180 度
 * 脉宽 = 500 + 角度 * 2000 / 180
 */
void Servo_SetAngle(uint8_t angle)
{
	uint16_t pulse;

	if (angle > 180) angle = 180;

	pulse = (uint16_t)(SERVO_MIN_PULSE + (uint16_t)((uint32_t)angle * 2000 / 180));
	TIM_SetCompare3(TIM4, pulse);
}
