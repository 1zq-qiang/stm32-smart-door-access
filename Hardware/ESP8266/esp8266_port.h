#ifndef __ESP8266_PORT_H
#define __ESP8266_PORT_H

#include "stm32f10x.h"

/*
 * 时钟源适配层 —— 门锁工程专用版
 *
 * esp8266.c 的状态机需要 uint32_t millis()（上电以来的毫秒数）。
 * 门锁工程原有 delay.c 用轮询 SysTick 实现 Delay_us/Delay_ms，没有 millis，
 * 且会反复改写 SysTick 寄存器，所以这里用 TIM2 独立提供 1ms 时基。
 *
 * 用法：main() 里初始化时钟后调用 ESP8266_Tick_Init() 一次即可。
 */
uint32_t millis(void);
void ESP8266_Tick_Init(void);

#endif /* __ESP8266_PORT_H */
