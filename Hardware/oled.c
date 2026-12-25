/**
 * oled.c —— 0.96寸 SSD1306 OLED 驱动（软件 I2C，SCL=PB6，SDA=PB7）
 * 屏幕 128x64，用 16x16 点阵，一行可放 8 个字，共 4 行（y = 0 / 16 / 32 / 48）
 */
#include "stm32f10x.h"
#include "delay.h"
#include "oled.h"
#include "oledfont.h"

/* -------------------- 引脚操作宏 -------------------- */
#define SCL_H()   GPIO_SetBits(OLED_SCL_PORT, OLED_SCL_PIN)
#define SCL_L()   GPIO_ResetBits(OLED_SCL_PORT, OLED_SCL_PIN)
#define SDA_H()   GPIO_SetBits(OLED_SDA_PORT, OLED_SDA_PIN)
#define SDA_L()   GPIO_ResetBits(OLED_SDA_PORT, OLED_SDA_PIN)

/* -------------------- 软件 I2C 基本时序 -------------------- */
static void I2C_Start(void)
{
	SDA_H();
	SCL_H();
	Delay_us(2);
	SDA_L();
	Delay_us(2);
	SCL_L();
	Delay_us(2);
}

static void I2C_Stop(void)
{
	SDA_L();
	Delay_us(2);
	SCL_H();
	Delay_us(2);
	SDA_H();
	Delay_us(2);
}

static void I2C_SendByte(uint8_t byte)
{
	uint8_t i;

	for (i = 0; i < 8; i++)
	{
		if (byte & 0x80) SDA_H();
		else             SDA_L();
		Delay_us(2);
		SCL_H();
		Delay_us(2);
		SCL_L();
		Delay_us(2);
		byte <<= 1;
	}
	/* 第 9 个时钟（应答位），这里不判断应答 */
	SDA_H();
	Delay_us(2);
	SCL_H();
	Delay_us(2);
	SCL_L();
	Delay_us(2);
}

/* -------------------- OLED 写命令 / 写数据 -------------------- */
static void OLED_WriteCmd(uint8_t cmd)
{
	I2C_Start();
	I2C_SendByte(0x78);   /* SSD1306 的 I2C 地址（SA0=0） */
	I2C_SendByte(0x00);   /* 0x00 表示后面是命令 */
	I2C_SendByte(cmd);
	I2C_Stop();
}

static void OLED_WriteDataBuf(const uint8_t *buf, uint16_t len)
{
	uint16_t i;

	I2C_Start();
	I2C_SendByte(0x78);   /* 地址 */
	I2C_SendByte(0x40);   /* 0x40 表示后面是显存数据 */
	for (i = 0; i < len; i++)
	{
		I2C_SendByte(buf[i]);
	}
	I2C_Stop();
}

/* 设置写显存的起点：x 为列(0~127)，page 为页(0~7)，每页 8 像素高 */
void OLED_SetPos(uint8_t x, uint8_t page)
{
	OLED_WriteCmd(0xB0 + page);              /* 设置页地址 */
	OLED_WriteCmd(x & 0x0F);                 /* 设置列地址低 4 位 */
	OLED_WriteCmd(0x10 | ((x >> 4) & 0x0F)); /* 设置列地址高 4 位 */
}

/* -------------------- 初始化 -------------------- */
void OLED_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

	/* 先把两根线拉高，再配置成开漏输出（OLED 模块上自带 4.7k 上拉电阻） */
	GPIO_SetBits(OLED_SCL_PORT, OLED_SCL_PIN);
	GPIO_SetBits(OLED_SDA_PORT, OLED_SDA_PIN);

	GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_OD;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin   = OLED_SCL_PIN;
	GPIO_Init(OLED_SCL_PORT, &GPIO_InitStructure);

	GPIO_InitStructure.GPIO_Pin = OLED_SDA_PIN;
	GPIO_Init(OLED_SDA_PORT, &GPIO_InitStructure);

	Delay_ms(100);   /* 等 OLED 上电稳定 */

	OLED_WriteCmd(0xAE);   /* 关显示 */
	OLED_WriteCmd(0xD5);   /* 时钟分频 */
	OLED_WriteCmd(0x80);
	OLED_WriteCmd(0xA8);   /* 复用率 1/64 */
	OLED_WriteCmd(0x3F);
	OLED_WriteCmd(0xD3);   /* 显示偏移 0 */
	OLED_WriteCmd(0x00);
	OLED_WriteCmd(0x40);   /* 起始行 0 */
	OLED_WriteCmd(0x8D);   /* 开电荷泵 */
	OLED_WriteCmd(0x14);
	OLED_WriteCmd(0x20);   /* 页寻址模式 */
	OLED_WriteCmd(0x02);
	OLED_WriteCmd(0xA1);   /* 左右方向：列 127 -> 0 */
	OLED_WriteCmd(0xC8);   /* 上下方向：COM 反向扫描 */
	OLED_WriteCmd(0xDA);   /* COM 引脚配置 */
	OLED_WriteCmd(0x12);
	OLED_WriteCmd(0x81);   /* 对比度 */
	OLED_WriteCmd(0xCF);
	OLED_WriteCmd(0xD9);   /* 预充电周期 */
	OLED_WriteCmd(0xF1);
	OLED_WriteCmd(0xDB);   /* VCOMH */
	OLED_WriteCmd(0x40);
	OLED_WriteCmd(0xA4);   /* 显示跟随显存 */
	OLED_WriteCmd(0xA6);   /* 正常显示（非反色） */
	OLED_WriteCmd(0x2E);   /* 关滚动 */
	OLED_WriteCmd(0xAF);   /* 开显示 */

	OLED_Clear();
}

/* -------------------- 清屏 / 清一行 -------------------- */
void OLED_Clear(void)
{
	uint8_t zero[128];
	uint8_t page, i;

	for (i = 0; i < 128; i++) zero[i] = 0x00;

	for (page = 0; page < 8; page++)
	{
		OLED_SetPos(0, page);
		OLED_WriteDataBuf(zero, 128);
	}
}

void OLED_ClearLine(uint8_t y)
{
	uint8_t zero[128];
	uint8_t page, i;

	for (i = 0; i < 128; i++) zero[i] = 0x00;

	page = (uint8_t)(y / 8);
	OLED_SetPos(0, page);
	OLED_WriteDataBuf(zero, 128);
	OLED_SetPos(0, page + 1);
	OLED_WriteDataBuf(zero, 128);
}

/* -------------------- 字库查找 -------------------- */
static const OLED_FontItem *OLED_FindFont(uint16_t code)
{
	uint16_t i;

	for (i = 0; i < OLED_Font16_Count; i++)
	{
		if (OLED_Font16[i].Code == code) return &OLED_Font16[i];
	}
	return 0;   /* 找不到就返回空 */
}

/* 把 UTF-8 的一个字符取出来，返回它的 Unicode 码点 */
static uint16_t UTF8_GetCode(const uint8_t **p)
{
	uint16_t code;
	const uint8_t *s = *p;

	if (s[0] < 0x80)
	{
		code = s[0];
		*p += 1;
	}
	else if ((s[0] & 0xE0) == 0xC0)
	{
		code = (uint16_t)((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
		*p += 2;
	}
	else if ((s[0] & 0xF0) == 0xE0)
	{
		code = (uint16_t)((s[0] & 0x0F) << 12) | (uint16_t)((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
		*p += 3;
	}
	else
	{
		code = '?';
		*p += 1;
	}
	return code;
}

/* -------------------- 显示函数 -------------------- */
void OLED_ShowChar16(uint8_t x, uint8_t y, uint16_t code)
{
	const OLED_FontItem *item = OLED_FindFont(code);
	uint8_t page = (uint8_t)(y / 8);

	if (item == 0) return;

	OLED_SetPos(x, page);                 /* 上半部分（第 0~7 行） */
	OLED_WriteDataBuf(item->Data, 16);

	OLED_SetPos(x, page + 1);             /* 下半部分（第 8~15 行） */
	OLED_WriteDataBuf(item->Data + 16, 16);
}

void OLED_ShowString16(uint8_t x, uint8_t y, const char *str)
{
	const uint8_t *p = (const uint8_t *)str;

	while (*p != 0)
	{
		if ((uint16_t)(x + 16) > 128) break;    /* 超出屏幕就不再画 */
		OLED_ShowChar16(x, y, UTF8_GetCode(&p));
		x += 16;
	}
}

uint8_t OLED_TextLen(const char *str)
{
	uint8_t n = 0;
	const uint8_t *p = (const uint8_t *)str;

	while (*p != 0)
	{
		UTF8_GetCode(&p);
		n++;
	}
	return n;
}

void OLED_ShowCenter(uint8_t y, const char *str)
{
	uint8_t n = OLED_TextLen(str);
	uint8_t x;

	if (n > 8) n = 8;                       /* 一行最多 8 个字 */
	x = (uint8_t)((128 - n * 16) / 2);
	OLED_ShowString16(x, y, str);
}
