#ifndef __AS608_UART_H
#define __AS608_UART_H

#include "stm32f10x.h"

/* --------------------------------------------------------------------------
 * AS608 指纹模块专用软件串口（TX + RX）
 *
 * 硬件串口已被人脸(USART1)和 WiFi(USART3)占用，USART2 未启用：
 *   USART1(PA9/PA10) -> 人脸 TX510  · USART3(PB10/PB11) -> WiFi ESP8266
 *   键盘 = GPIOA(PA0~PA7) 上的 4x4 矩阵键盘（普通 IO，不是串口）
 * 所以指纹用软件串口：TX 用普通 IO 逐位翻转，RX 用 EXTI 捕获起始位 + TIM3
 * 比较中断逐位采样（不占用主循环，不怕 Delay_ms 阻塞，57600 也不丢字节）。
 *
 * 【引脚/波特率都在这里改】如果实物接线和下面不符，改这几个宏即可。
 *   TX：单片机发 -> 模块 RX
 *   RX：模块发   -> 单片机收，必须用支持 EXTI 的脚（PB0 对应 EXTI0）
 * -------------------------------------------------------------------------- */
#define AS608_BAUD            57600UL

#define AS608_TX_PORT         GPIOB
#define AS608_TX_CLK          RCC_APB2Periph_GPIOB
#define AS608_TX_PIN          GPIO_Pin_5    /* PB5 -> 模块 RX */

#define AS608_RX_PORT         GPIOB
#define AS608_RX_CLK          RCC_APB2Periph_GPIOB
#define AS608_RX_PIN          GPIO_Pin_0    /* PB0 <- 模块 TX */

/* PB0 对应 EXTI0（若换脚，下面 4 个要一起改） */
#define AS608_RX_PORT_SOURCE  GPIO_PortSourceGPIOB
#define AS608_RX_PIN_SOURCE   GPIO_PinSource0
#define AS608_RX_EXTI_LINE    EXTI_Line0
#define AS608_RX_EXTI_IRQn    EXTI0_IRQn

void AS608_UART_Init(void);
void AS608_UART_SendBuf(const uint8_t *buf, uint16_t len);
uint16_t AS608_UART_Available(void);   /* 环形缓冲里可读字节数 */
uint8_t  AS608_UART_ReadByte(void);    /* 读一字节，空时返回 0 */
void     AS608_UART_Flush(void);       /* 丢弃缓冲里所有旧数据 */

#endif /* __AS608_UART_H */
