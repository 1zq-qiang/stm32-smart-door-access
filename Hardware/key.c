/**
 * key.c —— 4x4 矩阵键盘扫描
 * 行 PA0~PA3 输出（低电平有效），列 PA4~PA7 输入上拉
 */
#include "stm32f10x.h"
#include "delay.h"
#include "key.h"

static const uint16_t g_RowPin[4] = {GPIO_Pin_0, GPIO_Pin_1, GPIO_Pin_2, GPIO_Pin_3};
static const uint16_t g_ColPin[4] = {GPIO_Pin_4, GPIO_Pin_5, GPIO_Pin_6, GPIO_Pin_7};

/* 行 r、列 c 对应的键值
 * 键盘整体逆时针旋转 90° 安装后的布局：
 *   A  B  C  D
 *   3  6  9  #
 *   2  5  8  0
 *   1  4  7  *
 * 行列接线没变（R1~R4 = PA0~PA3，C1~C4 = PA4~PA7），只重排了字符标签
 */
static const char g_KeyMap[4][4] =
{
	{'A', 'B', 'C', 'D'},
	{'3', '6', '9', '#'},
	{'2', '5', '8', '0'},
	{'1', '4', '7', '*'}
};

void Key_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);

	/* 行：推挽输出，平时全部输出高电平 */
	GPIO_SetBits(GPIOA, KEY_ROW_MASK);
	GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin   = KEY_ROW_MASK;
	GPIO_Init(GPIOA, &GPIO_InitStructure);

	/* 列：上拉输入 */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
	GPIO_InitStructure.GPIO_Pin  = KEY_COL_MASK;
	GPIO_Init(GPIOA, &GPIO_InitStructure);
}

char Key_ReadRaw(void)
{
	uint8_t r, c;

	for (r = 0; r < 4; r++)
	{
		/* 先把 4 行全部拉高，再只把当前这一行拉低 */
		GPIO_SetBits(GPIOA, KEY_ROW_MASK);
		GPIO_ResetBits(GPIOA, g_RowPin[r]);
		Delay_us(20);            /* 等待列线上拉电阻把电平拉稳 */

		for (c = 0; c < 4; c++)
		{
			if (GPIO_ReadInputDataBit(GPIOA, g_ColPin[c]) == Bit_RESET)
			{
				GPIO_SetBits(GPIOA, KEY_ROW_MASK);
				return g_KeyMap[r][c];       /* 列被拉低 -> 这一行这一列的键按下 */
			}
		}
	}

	GPIO_SetBits(GPIOA, KEY_ROW_MASK);
	return 0;
}

char Key_Scan(void)
{
	static char s_LastKey = 0;     /* 上一次读到的稳定键值 */
	char key;
	char again;

	key = Key_ReadRaw();

	if (key != s_LastKey)
	{
		Delay_ms(10);              /* 消抖 */
		again = Key_ReadRaw();
		s_LastKey = again;

		if (again != 0) return again;   /* 只在刚按下时返回，一直按住不会重复触发 */
	}
	return 0;
}

/**
 * 判断某个键此刻是否仍然按着（连续采样 3 次，抗抖动）
 * 只给“长按”这类功能用
 */
uint8_t Key_IsDown(char key)
{
	uint8_t i;

	for (i = 0; i < 3; i++)
	{
		if (Key_ReadRaw() != key) return 0;
		Delay_us(300);
	}
	return 1;
}
