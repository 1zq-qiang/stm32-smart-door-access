#ifndef __OLED_H
#define __OLED_H

#include "stm32f10x.h"

/* ---------- 硬件连接（按你的接线） ----------
 * OLED VCC -> 3.3V
 * OLED GND -> GND
 * OLED SCL -> PB6
 * OLED SDA -> PB7
 * ------------------------------------------ */

#define OLED_SCL_PORT   GPIOB
#define OLED_SCL_PIN    GPIO_Pin_6
#define OLED_SDA_PORT   GPIOB
#define OLED_SDA_PIN    GPIO_Pin_7

void OLED_Init(void);
void OLED_Clear(void);
void OLED_ClearLine(uint8_t y);                    /* 清掉一行 16 像素高的区域 */

void OLED_SetPos(uint8_t x, uint8_t page);
void OLED_ShowChar16(uint8_t x, uint8_t y, uint16_t code);   /* 画 1 个 16x16 字符，y 取 0/16/32/48 */
void OLED_ShowString16(uint8_t x, uint8_t y, const char *str); /* 画一串字符，每个占 16 像素宽 */
void OLED_ShowCenter(uint8_t y, const char *str);            /* 水平居中显示 */
uint8_t OLED_TextLen(const char *str);                       /* 字符串有几个字 */

#endif
