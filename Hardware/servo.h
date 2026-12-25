#ifndef __SERVO_H
#define __SERVO_H

#include "stm32f10x.h"

/* ---------- 舵机（SG90 / MG90S 等）----------
 * 信号线 -> PB8（TIM4_CH3，硬件 PWM，50Hz）
 * 舵机 3 根线：棕 = GND，红 = 5V（独立电源），橙 = 信号
 *
 * 注意：舵机不要从单片机板子的 3.3V/5V 引脚取电！
 *       SG90 堵转电流能到 700mA，会把单片机拉复位。
 *       用单独 5V 电源，GND 与单片机共地。
 * ------------------------------------------ */

#define SERVO_PIN           GPIO_Pin_8
#define SERVO_MIN_PULSE     500      /* 0.5ms -> 0 度 */
#define SERVO_MAX_PULSE     2500     /* 2.5ms -> 180 度 */

/* 锁舌角度：锁住 / 打开（装好后如果方向相反，把这两个值对调） */
#define SERVO_LOCK_ANGLE    0
#define SERVO_UNLOCK_ANGLE  90

void Servo_Init(void);
void Servo_SetAngle(uint8_t angle);   /* angle: 0 ~ 180 */

#endif
