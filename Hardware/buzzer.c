/**
 * buzzer.c —— 蜂鸣器驱动（PB12）
 * 现在默认：平时静音，只有“密码验证通过、开锁”时才响一声长提示。
 * 想要按键音/失败音，把 buzzer.h 里的 BEEP_KEY_ENABLE、BEEP_FAIL_ENABLE 改成 1。
 */
#include "stm32f10x.h"
#include "delay.h"
#include "buzzer.h"

#if BUZZER_ON_LEVEL
	#define BUZZER_OUT_ON()    GPIO_SetBits(BUZZER_PORT, BUZZER_PIN)
	#define BUZZER_OUT_OFF()   GPIO_ResetBits(BUZZER_PORT, BUZZER_PIN)
#else
	#define BUZZER_OUT_ON()    GPIO_ResetBits(BUZZER_PORT, BUZZER_PIN)
	#define BUZZER_OUT_OFF()   GPIO_SetBits(BUZZER_PORT, BUZZER_PIN)
#endif

void Buzzer_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

	/* 关键：先把引脚写成“不响”的电平，再配置成输出，
	   否则配置成输出的那一瞬间会有一个很短的误响 */
	BUZZER_OUT_OFF();

	GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin   = BUZZER_PIN;
	GPIO_Init(BUZZER_PORT, &GPIO_InitStructure);

	Buzzer_Off();
}

void Buzzer_On(void)
{
	BUZZER_OUT_ON();
}

void Buzzer_Off(void)
{
	BUZZER_OUT_OFF();
}

void Buzzer_Beep(uint16_t ms)
{
	Buzzer_On();
	Delay_ms(ms);
	Buzzer_Off();
}

/* 按键音：很短的一声 */
void Buzzer_KeyTone(void)
{
#if BEEP_KEY_ENABLE
	Buzzer_Beep(30);
#endif
}

/* 验证成功：短 - 短 - 长（开锁时唯一的提示音，不受宏开关控制） */
void Buzzer_Success(void)
{
	Buzzer_Beep(120);
	Delay_ms(80);
	Buzzer_Beep(120);
	Delay_ms(80);
	Buzzer_Beep(400);
}

/* 验证失败：三声急促短音 */
void Buzzer_Fail(void)
{
#if BEEP_FAIL_ENABLE
	Buzzer_Beep(100);
	Delay_ms(80);
	Buzzer_Beep(100);
	Delay_ms(80);
	Buzzer_Beep(100);
#endif
}

/* 锁定警告：两声长音 */
void Buzzer_Warn(void)
{
#if BEEP_FAIL_ENABLE
	Buzzer_Beep(500);
	Delay_ms(200);
	Buzzer_Beep(500);
#endif
}
