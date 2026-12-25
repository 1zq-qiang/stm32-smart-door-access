#ifndef __ESP_UART_H
#define __ESP_UART_H

#include "stm32f10x.h"

/*
 * ESP8266 串口 —— 本工程用 USART3（PB10=TX, PB11=RX），115200 8N1。
 *
 * 为什么不用 USART2(PA2/PA3)：那两个脚被 4x4 矩阵键盘的行线 R3/R4 占用了。
 * 接线：PB10(USART3_TX) -> ESP RX, PB11(USART3_RX) <- ESP TX, GND 共地。
 *
 * 对外接口名沿用原 uart2 的 UART2_xxx，避免改动 esp8266.c；
 * 底层实现已改为 USART3。
 */
void UART2_Init(void);
void UART2_Flush(void);

uint8_t UART2_ReadByte(uint8_t *value);
uint16_t UART2_Available(void);

void UART2_SendByte(uint8_t value);
void UART2_SendBuf(const uint8_t *data, uint16_t length);
void UART2_SendString(const char *text);

#endif /* __ESP_UART_H */
