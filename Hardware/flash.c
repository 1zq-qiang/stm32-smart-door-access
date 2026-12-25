/**
 * flash.c —— 密码掉电保存（内部 Flash 最后一页）
 *
 * 为什么用最后一页：C8T6 一共 64KB，程序编译出来才 7KB 左右，
 * 最后一页（0x0800FC00，1KB）永远是空的，拿它存用户数据最安全，
 * 不需要外挂 EEPROM，也不用改电路。
 */
#include "stm32f10x.h"
#include "flash.h"

#define PWD_ADDR       0x0800FC00u     /* 最后一页首地址 */
#define PWD_MAGIC      0x504D5744u     /* "PMWD" */
#define PWD_CHECK_H    0xA5000000u     /* 校验字高 16 位 */

/* 从两个 32 位字里取出第 i 个字节 */
static uint8_t pw_byte(uint32_t w1, uint32_t w2, uint8_t i)
{
	if (i < 4) return (uint8_t)((w1 >> (i * 8)) & 0xFF);
	return (uint8_t)((w2 >> ((i - 4) * 8)) & 0xFF);
}

uint8_t Pwd_Load(char *pwd, uint8_t len)
{
	uint32_t magic = *(volatile uint32_t *)(PWD_ADDR);
	uint32_t w1    = *(volatile uint32_t *)(PWD_ADDR + 4);
	uint32_t w2    = *(volatile uint32_t *)(PWD_ADDR + 8);
	uint32_t check = *(volatile uint32_t *)(PWD_ADDR + 12);
	uint8_t  i, sum = 0, c;

	if (magic != PWD_MAGIC) return 0;                 /* 从没存过 */
	if ((check & 0xFFFF0000u) != PWD_CHECK_H) return 0;

	for (i = 0; i < 8; i++) sum += pw_byte(w1, w2, i);
	if ((check & 0xFFu) != sum) return 0;             /* 数据被破坏 */

	for (i = 0; i < len; i++)
	{
		c = pw_byte(w1, w2, i);
		if (c < '0' || c > '9') return 0;             /* 只接受 0~9 */
		pwd[i] = (char)c;
	}
	pwd[len] = 0;
	return 1;
}

uint8_t Pwd_Save(const char *pwd, uint8_t len)
{
	uint32_t w1 = 0, w2 = 0;
	uint8_t  i, sum = 0, c;
	FLASH_Status st;

	for (i = 0; i < 8; i++)
	{
		c = (i < len) ? (uint8_t)pwd[i] : 0;
		sum += c;
		if (i < 4) w1 |= ((uint32_t)c) << (i * 8);
		else       w2 |= ((uint32_t)c) << ((i - 4) * 8);
	}

	FLASH_Unlock();
	FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);

	st = FLASH_ErasePage(PWD_ADDR);
	if (st == FLASH_COMPLETE) st = FLASH_ProgramWord(PWD_ADDR,      PWD_MAGIC);
	if (st == FLASH_COMPLETE) st = FLASH_ProgramWord(PWD_ADDR + 4,  w1);
	if (st == FLASH_COMPLETE) st = FLASH_ProgramWord(PWD_ADDR + 8,  w2);
	if (st == FLASH_COMPLETE) st = FLASH_ProgramWord(PWD_ADDR + 12, PWD_CHECK_H | sum);

	FLASH_Lock();

	return (st == FLASH_COMPLETE) ? 1 : 0;
}

uint8_t Pwd_Erase(void)
{
	FLASH_Status st;

	FLASH_Unlock();
	FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);
	st = FLASH_ErasePage(PWD_ADDR);
	FLASH_Lock();

	return (st == FLASH_COMPLETE) ? 1 : 0;
}
