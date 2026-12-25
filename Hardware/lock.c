/**
 * lock.c —— 电子门锁控制
 * 开锁 / 落锁 时同时驱动两样东西：
 *   PB13 电平（继电器、电磁锁）
 *   PB8  舵机角度（做锁舌）
 */
#include "stm32f10x.h"
#include "lock.h"
#include "servo.h"

#if LOCK_UNLOCK_LEVEL
	#define LOCK_OUT_UNLOCK()  GPIO_SetBits(LOCK_PORT, LOCK_PIN)
	#define LOCK_OUT_RELOCK()  GPIO_ResetBits(LOCK_PORT, LOCK_PIN)
#else
	#define LOCK_OUT_UNLOCK()  GPIO_ResetBits(LOCK_PORT, LOCK_PIN)
	#define LOCK_OUT_RELOCK()  GPIO_SetBits(LOCK_PORT, LOCK_PIN)
#endif

void Lock_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

	/* 先把 PB13 写成“锁住”的电平，再配置输出，避免上电瞬间误动作 */
	LOCK_OUT_RELOCK();

	GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin   = LOCK_PIN;
	GPIO_Init(LOCK_PORT, &GPIO_InitStructure);

#if LOCK_USE_SERVO
	Servo_Init();
#endif

	Lock_Relock();      /* 上电默认锁住 */
}

void Lock_Unlock(void)
{
	LOCK_OUT_UNLOCK();

#if LOCK_USE_SERVO
	Servo_SetAngle(SERVO_UNLOCK_ANGLE);
#endif
}

void Lock_Relock(void)
{
	LOCK_OUT_RELOCK();

#if LOCK_USE_SERVO
	Servo_SetAngle(SERVO_LOCK_ANGLE);
#endif
}

uint8_t Lock_IsUnlocked(void)
{
	if (GPIO_ReadOutputDataBit(LOCK_PORT, LOCK_PIN)) return 1;
	return 0;
}
