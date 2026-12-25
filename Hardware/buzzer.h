#ifndef __BUZZER_H
#define __BUZZER_H

#include "stm32f10x.h"

/* ---------- 蜂鸣器 ----------
 * 蜂鸣器 I/O -> PB12
 *
 * BUZZER_ON_LEVEL：什么电平才会“响”
 *   1 = 高电平响（有些模块是高电平触发）
 *   0 = 低电平响（市面上大多数带三极管的 3 针模块都是低电平触发）
 * 现在默认 0。如果改成 0 之后完全不响，就改回 1。
 *
 * BEEP_KEY_ENABLE / BEEP_FAIL_ENABLE：按键音、失败音要不要响
 *   现在都是 0（静音），只保留“开锁成功”那一声长提示。
 *   答辩要演示三种提示音时，把它们改成 1 就恢复了。
 * -------------------------- */
#define BUZZER_PORT        GPIOB
#define BUZZER_PIN         GPIO_Pin_12
#define BUZZER_ON_LEVEL    0

#define BEEP_KEY_ENABLE    0     /* 按键“嘀”一声：0 关 / 1 开 */
#define BEEP_FAIL_ENABLE   0     /* 失败三短音、锁定警告：0 关 / 1 开 */

void Buzzer_Init(void);
void Buzzer_On(void);
void Buzzer_Off(void);
void Buzzer_Beep(uint16_t ms);      /* 响 ms 毫秒 */

/* 提示音：按键 / 成功 / 失败 / 锁定警告（后三个都受上面宏控制） */
void Buzzer_KeyTone(void);          /* “嘀” 一声短音 */
void Buzzer_Success(void);          /* 两声上扬 + 长音（开锁时响，不受宏控制） */
void Buzzer_Fail(void);             /* 三声急促短音 */
void Buzzer_Warn(void);             /* 两声长音（锁定） */

#endif
