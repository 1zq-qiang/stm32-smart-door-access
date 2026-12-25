#ifndef __KEY_H
#define __KEY_H

#include "stm32f10x.h"

/* ---------- 4x4 矩阵键盘接线 ----------
 * 行 R1~R4 -> PA0~PA3  （输出，平时高电平，扫描时拉低）
 * 列 C1~C4 -> PA4~PA7  （输入，上拉）
 * 按键布局（标准 4x4 数字键盘）：
 *       C1   C2   C3   C4
 * R1    1    2    3    A
 * R2    4    5    6    B
 * R3    7    8    9    C
 * R4    *    0    #    D
 * 返回值为字符：'0'~'9' 'A'~'D' '*' '#'，没有按键返回 0
 * ---------------------------------------- */

#define KEY_ROW_MASK   (GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_2 | GPIO_Pin_3)
#define KEY_COL_MASK   (GPIO_Pin_4 | GPIO_Pin_5 | GPIO_Pin_6 | GPIO_Pin_7)

void Key_Init(void);
char Key_ReadRaw(void);     /* 读当前按下的键（无消抖） */
char Key_Scan(void);        /* 带消抖，只在“刚按下”时返回一次键值 */
uint8_t Key_IsDown(char key);   /* 这个键现在是否仍被按住（长按检测用） */

#endif
