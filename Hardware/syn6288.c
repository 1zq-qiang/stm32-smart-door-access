 /**
 * syn6288.c —— SYN6288 / SYN6288E 中文语音合成驱动
 *
 * 【2026-11-21 改动】USART1 已让给 HLK-TX510 人脸模块（115200）。
 * 语音只需"发"、不需"收"，故改用软件串口 TX（PB14，9600），见 sw_uart.c。
 * 本文件的帧组包/校验逻辑不变，只把发送底层 tts_send_byte 从 USART1 换成 SW_UART。
 *
 * 帧格式（严格按《SYN6288 中文语音合成芯片数据手册》4.1 / 4.4.1）：
 *
 *   0xFD | 数据区长度(2字节, 高字节在前) | 命令字(1) | 命令参数(1) | 文本 | 异或校验(1)
 *
 *   数据区 = 命令字 + 命令参数 + 文本 + 校验
 *   数据区长度 = 文本字节数 + 3
 *   校验 = 帧头、长度高字节、长度低字节、命令字、命令参数、每个文本字节 —— 全部异或
 *
 *   命令字 0x01 = 合成播放
 *   命令参数 0x01 = 不加背景音乐 + 文本为 GB2312 编码
 *
 * 手册例子（"宇音天下" 8 字节文本）：
 *   FD 00 0B 01 01 D3 EE D2 F4 CC CC CF C2 C0
 *   0x0B = 11 = 8 + 3
 *
 * 单个文本不超过 200 字节。
 */
#include "stm32f10x.h"
#include "delay.h"
#include "syn6288.h"
#include "sw_uart.h"

static void tts_send_byte(uint8_t b)
{
	SW_UART_SendByte(b);   /* 软件串口 TX（PB14） */
}

/**
 * 按指定波特率初始化软件串口（自检时用，正常只用 TTS_Init）
 * 现在只是设置软件串口的位宽，不再碰 USART1（已给人脸模块）。
 */
void TTS_InitBaud(uint32_t baud)
{
	SW_UART_Init(baud);
}

void TTS_Init(void)
{
	TTS_InitBaud(TTS_BAUDRATE);
}

/**
 * 播报一句
 * gb_text：以 0x00 结尾的 GB2312 字节串（用 tts_text.h 里的数组）
 */
void TTS_Speak(const uint8_t *gb_text)
{
	uint8_t  i;
	uint8_t  n = 0;
	uint16_t len;
	uint8_t  ecc;

	if (gb_text == 0) return;

	while (gb_text[n] != 0x00) n++;       /* GB2312 字节里不会出现 0x00 */
	if (n == 0 || n > 200) return;        /* 单帧最多 200 字节文本 */

	len = (uint16_t)(n + 3);              /* 命令字 1 + 命令参数 1 + 文本 n + 校验 1 */

	/* 异或校验：帧头 + 长度两字节 + 命令字 + 命令参数 */
	ecc = (uint8_t)(0xFD ^ 0x00 ^ (len >> 8) ^ (len & 0xFF) ^ 0x01 ^ 0x01);

	tts_send_byte(0xFD);
	tts_send_byte((uint8_t)(len >> 8));   /* 长度高字节（目前都 < 256，恒为 0x00） */
	tts_send_byte((uint8_t)(len & 0xFF)); /* 长度低字节 */
	tts_send_byte(0x01);                  /* 命令字：语音合成播放 */
	tts_send_byte(0x01);                  /* 命令参数：无背景音乐 + GB2312 编码 */

	for (i = 0; i < n; i++)
	{
		tts_send_byte(gb_text[i]);
		ecc ^= gb_text[i];
	}

	tts_send_byte(ecc);
}

/**
 * 立刻掐断当前播报
 * 手册 4.4.3：停止合成 = FD 00 02 02 FD（无命令参数，长度 2 = 命令字 1 + 校验 1）
 */
void TTS_Stop(void)
{
	tts_send_byte(0xFD);
	tts_send_byte(0x00);
	tts_send_byte(0x02);
	tts_send_byte(0x02);
	tts_send_byte(0xFD);                  /* 0xFD ^ 0x00 ^ 0x02 ^ 0x02 = 0xFD */
}
