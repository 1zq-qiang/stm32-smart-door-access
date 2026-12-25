#ifndef __LOCK_H
#define __LOCK_H

#include "stm32f10x.h"

/* ---------- 电子门锁 ----------
 * 两套执行器，开锁/落锁时同时动作，接哪个都行：
 *   1) 继电器（电磁锁）-> PB13
 *   2) 舵机（做锁舌）  -> PB8（PWM 在 servo.c 里配置）
 *
 * LOCK_UNLOCK_LEVEL：PB13 什么电平算“开锁”，默认 1（高电平）。
 *                    继电器是低电平触发就改成 0。
 * LOCK_USE_SERVO：    1 = 同时驱动舵机；只想用继电器就改 0。
 * ---------------------------------------------- */
#define LOCK_PORT           GPIOB
#define LOCK_PIN            GPIO_Pin_13
#define LOCK_UNLOCK_LEVEL   1
#define LOCK_USE_SERVO      1

void Lock_Init(void);
void Lock_Unlock(void);          /* 开锁：PB13 动作 + 舵机转到开锁角 */
void Lock_Relock(void);          /* 落锁：PB13 复位 + 舵机转回锁住角 */
uint8_t Lock_IsUnlocked(void);   /* 1 = 当前处于开锁状态 */

#endif
