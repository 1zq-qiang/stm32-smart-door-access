#ifndef __SW_UART_H
#define __SW_UART_H

#include "stm32f10x.h"

/* --------------------------------------------------------------------------
 * 软件串口（仅 TX）—— 用普通 GPIO 模拟 UART 发送
 * --------------------------------------------------------------------------
 * 用途：USART1 让给 HLK-TX510 人脸模块后，SYN6288 语音只剩"发"的需求，
 *       用一根空闲 IO 模拟 TX 即可（9600 8N1，只发不收）。
 * 为什么要软件实现：C8T6 只有 3 个硬件串口，已全部占用
 *   USART1 -> 人脸 · USART2(PA2/PA3) -> 键盘 · USART3 -> WiFi。
 *
 * 引脚与波特率在 sw_uart.c 顶部宏里改。发送是阻塞的（9600 下 1 字节约 1ms，
 * 一帧语音几十字节 = 几十 ms），语音播报期间不影响按键/WiFi 的中断响应，
 * 只是一次播报会占用主循环几十毫秒，和原来硬件串口等待发送的时间相当。
 */
void SW_UART_Init(uint32_t baud);
void SW_UART_SendByte(uint8_t b);
void SW_UART_SendBuf(const uint8_t *buf, uint16_t len);

#endif /* __SW_UART_H */
