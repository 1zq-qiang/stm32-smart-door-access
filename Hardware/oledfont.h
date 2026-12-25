/**
 * oledfont.h —— 16x16 点阵字库（由 Tools/gen_font.py 自动生成，请勿手改）
 * 每字符 32 字节：前16字节=上半页，后16字节=下半页，列行式取模
 */
#ifndef __OLEDFONT_H
#define __OLEDFONT_H

#include "stm32f10x.h"

typedef struct
{
	uint16_t Code;          /* Unicode 码点，ASCII 为 0x0020~0x007E */
	uint8_t  Data[32];      /* 16x16 点阵 */
} OLED_FontItem;

extern const OLED_FontItem OLED_Font16[];
extern const uint16_t OLED_Font16_Count;

#endif
