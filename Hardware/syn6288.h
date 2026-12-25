#ifndef __SYN6288_H
#define __SYN6288_H

#include "stm32f10x.h"

/* ---------- SYN6288 中文语音合成模块 ----------
 * 【2026-11-21 改】USART1 让给 HLK-TX510 人脸模块，语音改用软件串口 TX。
 * 接法：
 *   STM32 PB14 (软件串口 TX) -> SYN6288 的 RXD
 *   SYN6288 的 TXD 悬空（只播报不读状态）
 *   GND 必须共地！不共地一定不出声或者出杂音
 *   模块 VCC 建议接 5V（3.3V 也能响，但音量小一半）
 *   喇叭直接接模块的 SPK+ / SPK-
 *
 * 波特率：出厂默认 9600，少数批次是 115200。
 *         接了没声音先确认这一点，改下面的宏即可。
 *
 * 说明：播报的文本必须是 GB2312 字节，工程里统一用 tts_text.h 里生成好的数组，
 *       不要在代码里直接写中文字符串传进来（UTF-8 会被读成杂音）。
 * ----------------------------------------------- */

#define TTS_BAUDRATE    9600

void TTS_Init(void);
void TTS_InitBaud(uint32_t baud);         /* 换波特率重新初始化（排查没声音时用） */
void TTS_Speak(const uint8_t *gb_text);   /* 传入 tts_text.h 里的数组，如 TTS_PWD_OK */
void TTS_Stop(void);

#endif
