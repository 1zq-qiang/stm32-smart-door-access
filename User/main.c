/**
 ******************************************************************************
 * 文件名   ：main.c
 * 芯片     ：STM32F103C8T6（72MHz）
 * 功能     ：电子门禁 —— 6 位数字密码验证 + 修改密码（掉电保存）
 *
 * 硬件接线：
 *   OLED      VCC->3.3V  GND->GND  SCL->PB6  SDA->PB7
 *   键盘      行 R1~R4 -> PA0~PA3（输出）  列 C1~C4 -> PA4~PA7（输入上拉）
 *   蜂鸣器    I/O -> PB12（低电平响，只在开锁成功响）
 *   舵机      信号 -> PB8（TIM4_CH3），VCC 接独立 5V，GND 与板子共地
 *   继电器    IN -> PB13（可选，与舵机同步动作）
 *   语音      RXD -> PB14（软件串口 TX，9600；USART1 已让给人脸）
 *   人脸      TX510 SD0->PA10, SCLK->PA9（USART1, 115200），5V 独立供电
 *   指纹      AS608(8脚) Vi->3.3V, Vt->3.3V, GND->GND, Tx->PB0, Rx->PB5
 *             WAK/U+/U- 悬空；软件串口 57600：EXTI0 捕获 + TIM3 采样
 *             （Vi 与 Vt 两路电源都必须接；Vt 只能 3.3V，接 5V 会烧）
 *
 * 键盘用法（待机界面）：
 *   0~9      输入数字，输满 6 位自动验证
 *   *        退格（删最后一位）
 *   #        确认
 *   长按 #   按住 1.2 秒 -> 进入「修改密码」
 *   A        短按：有输入=清空 / 没输入=录入人脸；长按 1.2 秒 = 录入指纹
 *             ⚠ 录入人脸/指纹前都要先输 6 位管理密码（# 确认、A 取消）
 *   B        人脸识别一次
 *   C        短按 = 删除全部人脸；长按 1.2 秒 = 清空全部指纹
 *   D        短按 = 系统信息；长按 1.2 秒 = 查看已录入人脸/指纹（0xC4 查询）
 *            上电瞬间长按 = 语音自检（仅开机阶段）
 *   另：人脸/指纹上电后自动识别，靠近/按手指即可开锁（各带 4 秒冷却）
 *
 * 密码存在 Flash 最后一页（0x0800FC00），断电不丢；
 * 第一次烧录时 Flash 里没有记录，用默认密码 123456。
 ******************************************************************************
 */
#include "stm32f10x.h"
#include "delay.h"
#include "oled.h"
#include "key.h"
#include "buzzer.h"
#include "lock.h"
#include "flash.h"
#include "syn6288.h"
#include "tts_text.h"
#include "sw_uart.h"
#include "tx510.h"
#include "as608.h"
#include "esp8266.h"
#include "esp8266_port.h"
#include <string.h>

/* -------------------- 可修改的参数 -------------------- */
#define PWD_LEN            6        /* 密码位数 */
#define PWD_ERR_MAX        3        /* 连续错几次就锁定 */
#define LOCK_SECONDS       30       /* 锁定多少秒 */
#define UNLOCK_SECONDS     3        /* 开锁保持多少秒（要求 3~5 秒） */
#define LONGPRESS_MS       1200     /* # 按住多久算长按 */

/* 按键操作后，临时屏蔽人脸自动开锁的时长：
 * 输密码时脸常正对摄像头，人脸自动识别会把"密码错误"提示覆盖成
 * "人脸识别开锁"并开门，两种开锁方式打架。按键后这段时间内只认密码。
 * 只对数字 / * / # 这类"正在输密码"的按键生效；A/B/C/D 功能键不屏蔽，
 * 以免按完功能键后刷脸不开门。 */
#define FACE_PWD_BLOCK_MS  4000UL

#define DEFAULT_PWD        "123456" /* 第一次上电的默认密码 */

/* -------------------- 运行状态 -------------------- */
static char    g_Password[PWD_LEN + 1];   /* 当前密码（从 Flash 读出来） */
static char    g_InputBuf[PWD_LEN + 1];   /* 用户输入缓冲 */
static uint8_t g_InputCnt = 0;            /* 已经输入了几位 */
static uint8_t g_ErrCnt   = 0;            /* 连续输错次数 */

/* 云端远程开锁：非阻塞倒计时（避免卡住 WiFi 状态机） */
static uint32_t g_cloud_unlock_until = 0; /* 云端开锁保持到的时刻(ms)，0=无 */
static uint8_t  g_cloud_opened       = 0; /* 当前是否处于云端开锁状态 */

/* ThingsCloud 门禁属性上报（替代旧厨房工程的 gas/water 那套） */
static uint32_t g_unlock_count    = 0;   /* 累计开锁次数（本次上电） */
static char     g_unlock_method[16] = "未开锁"; /* 最近开锁方式（中文，直接上报到平台） */
static uint32_t g_face_block_until = 0U;   /* 人脸自动开锁屏蔽截止时刻(ms)，0=不屏蔽 */

/* 长按 D 查看已录入：0xC4 查询人脸是异步的，用请求标志+超时兜底 */
static uint8_t  s_query_pending = 0U;
static uint32_t s_query_ms      = 0U;

/* -------------------- 函数声明 -------------------- */
static void UI_ShowMain(void);
static void UI_UpdateInput(void);
static void UI_ShowSuccess(uint8_t sec);
static void UI_ShowFail(uint8_t left);
static void UI_ShowLocked(uint8_t sec);
static void UI_ShowInfo(void);
static void UI_ShowEnrolled(uint8_t face_queried);

static void Pwd_ClearInput(void);
static uint8_t Pwd_Equal(const char *a, const char *b);
static void Pwd_Verify(void);
static void DoUnlock(void);
static void DoFail(void);
static void DoLockout(void);

/* ThingsCloud 门禁属性：驱动发送前回调（填充最新状态）+ 请求上报 */
static void CloudFillDoorAttrs(void);
static const char *WifiStatusCN(const char *en);
static uint8_t CloudCmdHandler(const char *action);
static void CloudAttrSetHandler(const char *key, const char *json_value);

/* 人脸模块（TX510）回调与业务处理 */
static void FaceResultHandler(uint8_t cmd, uint8_t result, uint16_t user_id);
static void Face_Unlock(void);
static void Face_Menu_Enroll(void);
static void Face_Menu_Verify(void);
static void Face_Menu_DelAll(void);

/* 指纹模块（AS608）回调与业务处理 */
static void FpResultHandler(AS608_Event event, uint16_t param);
static void Fp_Unlock(uint16_t id);
static void Fp_Menu_Enroll(void);
static void Fp_Menu_DelAll(void);

static uint8_t Pwd_Input(const char *title, const char *hint, char *out);
static uint8_t Pwd_Confirm(const char *title, const char *hint);
static void DoChangePwd(void);
static void DoTtsSelfTest(void);

/* ============================================================
 *                        界面显示
 * ============================================================ */

/* 主界面（等待输入） */
static void UI_ShowMain(void)
{
	OLED_Clear();
	OLED_ShowCenter(0,  "门禁密码锁");
	OLED_ShowCenter(16, "输入6位密码");
	UI_UpdateInput();
	OLED_ShowCenter(48, "#确认 *删除");
}

/* 只刷新第 2 行：已输入的显示 * ，没输入的显示 _ */
static void UI_UpdateInput(void)
{
	uint8_t i;

	for (i = 0; i < PWD_LEN; i++)
	{
		OLED_ShowChar16((uint8_t)(16 + i * 16), 32,
		                (i < g_InputCnt) ? (uint16_t)'*' : (uint16_t)'_');
	}
}

/* 验证成功界面：显示还剩几秒落锁 */
static void UI_ShowSuccess(uint8_t sec)
{
	OLED_Clear();
	OLED_ShowCenter(0,  "验证成功");
	OLED_ShowCenter(16, "门锁已开");
	OLED_ShowChar16(24, 32, (uint16_t)('0' + sec));
	OLED_ShowString16(40, 32, "秒后落锁");
}

/* 验证失败界面：left = 还允许试几次 */
static void UI_ShowFail(uint8_t left)
{
	OLED_Clear();
	OLED_ShowCenter(0,  "验证失败");
	OLED_ShowCenter(16, "密码错误");
	OLED_ShowString16(32, 32, "剩余");
	OLED_ShowChar16(64, 32, (uint16_t)('0' + left));
	OLED_ShowString16(80, 32, "次");
	OLED_ShowCenter(48, "#重试");
}

/* 锁定界面：sec = 剩余锁定秒数 */
static void UI_ShowLocked(uint8_t sec)
{
	OLED_Clear();
	OLED_ShowCenter(0,  "系统锁定");
	OLED_ShowString16(16, 16, "密码错误");
	OLED_ShowChar16(80, 16, (uint16_t)('0' + PWD_ERR_MAX));
	OLED_ShowString16(96, 16, "次");
	OLED_ShowCenter(32, "请等待");

	/* 倒计时固定两位，屏幕上数字不会左右跳 */
	if (sec >= 10)
	{
		OLED_ShowChar16(40, 48, (uint16_t)('0' + sec / 10));
		OLED_ShowChar16(56, 48, (uint16_t)('0' + sec % 10));
	}
	else
	{
		OLED_ShowChar16(40, 48, (uint16_t)'0');
		OLED_ShowChar16(56, 48, (uint16_t)('0' + sec));
	}
	OLED_ShowString16(72, 48, "秒");
}

/* D 键：系统信息 */
static void UI_ShowInfo(void)
{
	OLED_Clear();
	OLED_ShowCenter(0,  "WiFi状态");
	OLED_ShowCenter(16, WifiStatusCN(ESP8266_StatusText()));
	OLED_ShowCenter(32, "密码6位 锁3次");
	OLED_ShowCenter(48, "长按D查录入");
	Delay_ms(3000);
	UI_ShowMain();
}

/* uint16 转十进制字符串（避免引入 stdio；Num2Str 用静态缓冲，用完立刻拷走） */
static const char *Num2Str(uint16_t v)
{
	static char b[6];
	char t[5];
	uint8_t i = 0U, k = 0U;

	if (v == 0U)
	{
		b[i++] = '0';
	}
	else
	{
		while (v > 0U) { t[k++] = (char)('0' + (v % 10U)); v /= 10U; }
		while (k > 0U) b[i++] = t[--k];
	}
	b[i] = '\0';
	return b;
}

/* 长按 D：显示已录入的人脸/指纹数量 + 人脸 ID 列表
 * face_queried: 1=0xC4 查询成功；0=查询失败/超时（部分固件不支持 0xC4） */
static void UI_ShowEnrolled(uint8_t face_queried)
{
	char line[16];
	uint8_t i, n;
	uint16_t fp;

	OLED_Clear();
	OLED_ShowCenter(0, "已录入信息");

	if (face_queried != 0U)
	{
		n = TX510_GetUserCount();
		strcpy(line, "人脸");
		strcat(line, Num2Str(n));
		strcat(line, "人");
		OLED_ShowCenter(16, line);

		/* ID 列表：一行最多 8 个字，只显示前 3 个 */
		strcpy(line, "ID:");
		for (i = 0U; (i < TX510_MAX_IDS) && (i < 3U); i++)
		{
			if (i != 0U) strcat(line, " ");
			strcat(line, Num2Str(TX510_GetUserId(i)));
		}
		OLED_ShowCenter(32, line);
	}
	else
	{
		OLED_ShowCenter(16, "人脸查询失败");
		OLED_ShowCenter(32, "检查人脸模块");
	}

	fp = AS608_GetTemplateCount();
	strcpy(line, "指纹");
	strcat(line, Num2Str(fp));
	strcat(line, "枚");
	OLED_ShowCenter(48, line);
}

/* ============================================================
 *                        密码逻辑
 * ============================================================ */

static void Pwd_ClearInput(void)
{
	uint8_t i;

	g_InputCnt = 0;
	for (i = 0; i <= PWD_LEN; i++)
	{
		g_InputBuf[i] = 0;
	}
}

/* 两个等长密码串逐位比较 */
static uint8_t Pwd_Equal(const char *a, const char *b)
{
	uint8_t i;

	for (i = 0; i < PWD_LEN; i++)
	{
		if (a[i] != b[i]) return 0;
	}
	return 1;
}

/* 逐位比较输入的密码 */
static void Pwd_Verify(void)
{
	if (Pwd_Equal(g_InputBuf, g_Password)) DoUnlock();
	else                                   DoFail();
}

/* 验证通过：开锁 3 秒 -> 自动落锁 */
static void DoUnlock(void)
{
	uint8_t sec;

	g_ErrCnt = 0;
	Pwd_ClearInput();

	Lock_Unlock();
	Buzzer_Success();
	TTS_Speak(TTS_PWD_OK);    /* 密码正确，门已打开 */

	g_unlock_count++;
	strcpy(g_unlock_method, "密码开锁");
	ESP8266_RequestPublish(); /* 上报：门已开（密码） */

	for (sec = UNLOCK_SECONDS; sec > 0; sec--)
	{
		UI_ShowSuccess(sec);
		Delay_ms(1000);
	}

	Lock_Relock();
	TTS_Speak(TTS_RELOCK);    /* 门已自动上锁 */
	strcpy(g_unlock_method, "自动落锁");
	ESP8266_RequestPublish(); /* 上报：门已落锁 */

	OLED_Clear();
	OLED_ShowCenter(16, "自动落锁");
	Delay_ms(800);

	UI_ShowMain();
}

/* ============================================================
 *              ThingsCloud 门禁属性上报
 * ============================================================ */
/* WiFi 状态英文 -> 中文，避免平台/浏览器机翻成"州/确实如此"这类怪词 */
static const char *WifiStatusCN(const char *en)
{
	if (en == 0)            return "未知";
	if (strcmp(en, "ONLINE") == 0) return "在线";
	if (strcmp(en, "INIT") == 0)   return "初始化中";
	if (strcmp(en, "WIFI") == 0)   return "连接WiFi中";
	if (strcmp(en, "CLOUD") == 0)  return "连接云端中";
	if (strcmp(en, "SEND") == 0)   return "上报中";
	if (strcmp(en, "RETRY") == 0)  return "重连中";
	if (strcmp(en, "BOOT") == 0)   return "启动中";
	if (strcmp(en, "RESET") == 0)  return "复位中";
	return "未知";
}

/* 由 esp8266 驱动在"真正要发 AT+TCPUB 前"调用，填入最新门禁状态。
 * 这里只负责填数据，发送/节流由驱动完成，不会和状态机冲突。 */
static void CloudFillDoorAttrs(void)
{
	uint8_t unlocked = (uint8_t)(Lock_IsUnlocked() || g_cloud_opened);

	ESP8266_BeginAttrs();
	/* 物模型 door_ctrl（属性类型【推】/ Switch，布尔）：门开=true，落锁=false。
	 * 开锁/落锁动作完成后立即上报，手机上的开关跟随真实门状态，
	 * 3 秒自动落锁后自动弹回"关"。 */
	ESP8266_AttrSetBool("door_ctrl",     unlocked);
	ESP8266_AttrSetStr ("state",         unlocked ? "已开锁" : "已上锁");
	ESP8266_AttrSetStr ("door_open",     unlocked ? "开门" : "关门");
	ESP8266_AttrSetStr ("unlock_method", g_unlock_method);
	ESP8266_AttrSetUInt("unlock_count",  g_unlock_count);
	ESP8266_AttrSetUInt("pwd_error",     g_ErrCnt);
	ESP8266_AttrSetUInt("uptime",        millis() / 1000U);
	ESP8266_AttrSetStr ("wifi_status",   WifiStatusCN(ESP8266_StatusText()));
}

/* ============================================================
 *              云端远程开锁（手机 ThingsCloud 下发命令）
 * ============================================================ */

/* ThingsCloud 命令回调：收到 {"action":"open"} -> action="open"
 * 返回 1=执行成功，0=失败。由 esp8266.c 解析 JSON 后调用。 */
static uint8_t CloudCmdHandler(const char *action)
{
	if (strcmp(action, "open") == 0)
	{
		Lock_Unlock();                       /* 舵机转到开锁角 + PB13 */
		Buzzer_Success();
		TTS_Speak(TTS_PWD_OK);               /* 密码正确，门已打开 */
		g_cloud_opened       = 1;
		g_cloud_unlock_until = millis() + (uint32_t)UNLOCK_SECONDS * 1000U;
		g_unlock_count++;
		strcpy(g_unlock_method, "远程开锁");
		ESP8266_RequestPublish();   /* 上报：门已开（云端） */
		OLED_Clear();
		OLED_ShowCenter(16, "远程开锁");
		return 1;
	}
	else if (strcmp(action, "close") == 0)
	{
		/* 主动落锁：立刻取消倒计时 */
		Lock_Relock();
		g_cloud_opened       = 0;
		g_cloud_unlock_until = 0;
		strcpy(g_unlock_method, "自动落锁");
		ESP8266_RequestPublish();   /* 上报：门已落锁（云端） */
		OLED_Clear();
		OLED_ShowCenter(16, "远程落锁");
		return 1;
	}
	return 0;   /* 未知 action -> 回报失败 */
}

/* ============================================================
 *     ThingsCloud 物模型 door_ctrl（属性类型【推】/ Switch）
 *     {"door_ctrl":true} -> 开锁    {"door_ctrl":false} -> 上锁
 * ============================================================ */

/* 开锁 / 上锁动作入口：沿用云端命令那套执行逻辑（舵机 + 蜂鸣 + 语音 +
 * 3 秒自动落锁），动作完成后立刻请求上报，把真实门状态同步回 App 开关。 */
static void unlock_door(void)
{
	if (CloudCmdHandler("open") != 0U)
	{
		ESP8266_RequestPublish();   /* 上报 door_ctrl=true */
	}
}

static void lock_door(void)
{
	if (CloudCmdHandler("close") != 0U)
	{
		ESP8266_RequestPublish();   /* 上报 door_ctrl=false */
	}
}

/* 宽松解析 JSON 布尔：兼容 true/false、1/0，以及平台当字符串下发的
 * "true"/"1" 形式。返回 0=false、1=true、2=无法识别。 */
static uint8_t ParseJsonBool(const char *v)
{
	while ((*v == ' ') || (*v == '\t') || (*v == '"')) v++;
	if ((strncmp(v, "true", 4U) == 0) || (*v == '1')) return 1U;
	if ((strncmp(v, "false", 5U) == 0) || (*v == '0')) return 0U;
	return 2U;
}

/* MQTT 接收回调（+TCPUSH:<json>）：App 面板开关 / 平台下发规则都走这里。
 * 驱动已把 JSON 拆成 key/value 对，value 是原始 JSON 文本。 */
static void CloudAttrSetHandler(const char *key, const char *json_value)
{
	uint8_t val;

	if (key == 0 || json_value == 0) return;

	/* 主用 key：door_ctrl（属性类型【推】/ Switch）。
	 * 兼容别名：door_switch（上一版物模型）、unlock / app_unlock（更早自建的
	 * "app开锁"属性），这样平台上不管最后留下的标识符是哪一个，拨开关都能开门。
	 * 语义统一：true=开锁（3 秒自动落锁），false=立即上锁。 */
	if ((strcmp(key, "door_ctrl") != 0) &&
	    (strcmp(key, "door_switch") != 0) &&
	    (strcmp(key, "unlock") != 0) &&
	    (strcmp(key, "app_unlock") != 0))
	{
		return;
	}

	val = ParseJsonBool(json_value);
	if (val == 1U)      unlock_door();
	else if (val == 0U) lock_door();
}

/* 主循环里调用：云端/人脸开锁保持时间到 -> 自动落锁（非阻塞） */
static void CloudUnlock_Maintain(void)
{
	if (g_cloud_opened == 0U) return;

	/* 兜底：万一只置了"门已开"却没置截止时刻（旧路径或异常），
	 * 立刻落锁复位，避免 g_cloud_opened 一直是 1 导致人脸/云端开锁全部被忽略。 */
	if (g_cloud_unlock_until == 0U)
	{
		Lock_Relock();
		g_cloud_opened = 0U;
		strcpy(g_unlock_method, "自动落锁");
		ESP8266_RequestPublish();
		UI_ShowMain();
		return;
	}

	if (millis() >= g_cloud_unlock_until)
	{
		Lock_Relock();
		g_cloud_opened       = 0;
		g_cloud_unlock_until = 0;
		strcpy(g_unlock_method, "自动落锁");
		ESP8266_RequestPublish();            /* 上报：门已自动落锁 */
		TTS_Speak(TTS_RELOCK);               /* 门已自动上锁 */
		UI_ShowMain();
	}
}

/* ============================================================
 *              HLK-TX510 人脸识别（USART1，115200）
 * ============================================================ */
/* 复用云端开锁那套 3 秒倒计时（g_cloud_opened/g_cloud_unlock_until），
 * 只把 unlock_method 改成"人脸识别"。加一个冷却时间，防止人站在摄像头前
 * 时自动识别每 1.5s 重复触发开锁。
 * 旧版 6 秒：开门 3 秒 + 落锁后还要再等 3 秒刷脸才响应，
 * 短时间再刷一次脸完全没反应，用户就会觉得"有时候刷脸不开门"。
 * 现在 4 秒 = 开门 3 秒 + 落锁后静默 1 秒，既不会反复开合，也不会误判成故障。 */
#define FACE_RELOCK_COOLDOWN_MS   4000UL
static uint32_t g_face_last_ok_ms = 0U;

/* 人脸识别成功 -> 开锁（与密码/云端开锁行为一致） */
static void Face_Unlock(void)
{
	uint32_t now = millis();

	if (g_cloud_opened != 0U) return;          /* 门已开，忽略 */
	if ((g_face_last_ok_ms != 0U) &&
	    ((now - g_face_last_ok_ms) < FACE_RELOCK_COOLDOWN_MS)) return;

	g_face_last_ok_ms = now;
	Lock_Unlock();
	Buzzer_Success();
	TTS_Speak(TTS_FACE_OK);                    /* 人脸识别成功，门已打开 */

	g_cloud_opened       = 1;                  /* 复用 3 秒自动落锁倒计时 */
	g_cloud_unlock_until = now + (uint32_t)UNLOCK_SECONDS * 1000U;
	g_unlock_count++;
	strcpy(g_unlock_method, "人脸识别");
	ESP8266_RequestPublish();                  /* 上报平台：人脸识别开锁 */

	OLED_Clear();
	OLED_ShowCenter(16, "人脸识别开锁");
}

/* TX510 结果回调：由 TX510_Task 在主循环里派发 */
static void FaceResultHandler(uint8_t cmd, uint8_t result, uint16_t user_id)
{
	(void)user_id;

	if (cmd == TX510_CMD_VERIFY)
	{
		if (result == TX510_OK)
		{
			/* 若用户正在操作密码/刚操作完，忽略人脸自动开锁，
			 * 避免把"密码错误"提示覆盖成"人脸识别开锁"。
			 * B 键主动刷脸已在按键处理里把屏蔽清零，不受影响。 */
			if ((g_face_block_until != 0U) && (millis() < g_face_block_until))
			{
				return;
			}
			Face_Unlock();
		}
		/* 无人脸/匹配失败不打扰用户，自动识别会持续尝试 */
	}
	else if (cmd == TX510_CMD_ENROLL)
	{
		if (result == TX510_OK)
		{
			OLED_Clear();
			OLED_ShowCenter(16, "人脸录入成功");
			TTS_Speak(TTS_SAVED);              /* 复用"密码修改成功"音色 */
		}
		else
		{
			OLED_Clear();
			OLED_ShowCenter(16, "人脸录入失败");
			TTS_Speak(TTS_FACE_FAIL);
		}
		Delay_ms(1200);
		UI_ShowMain();
	}
	else if (cmd == TX510_CMD_DELALL)
	{
		if (result == TX510_OK)
		{
			OLED_Clear();
			OLED_ShowCenter(16, "人脸已清空");
		}
		else
		{
			OLED_Clear();
			OLED_ShowCenter(16, "删除失败");
		}
		TTS_Speak(TTS_FACE_DEL);
		Delay_ms(1200);
		UI_ShowMain();
	}
	else if (cmd == TX510_CMD_QUERY)
	{
		/* 0xC4 查询结果：清 pending，显示已录入界面 */
		s_query_pending = 0U;
		UI_ShowEnrolled((result == TX510_OK) ? 1U : 0U);
		Delay_ms(3000);
		UI_ShowMain();
	}
	/* D1(自动识别配置)等命令的返回直接忽略 */
}

/* ============================================================
 * 指纹模块（AS608）
 * ============================================================ */
#define FP_RELOCK_COOLDOWN_MS  4000UL
static uint32_t g_fp_last_ok_ms = 0U;

/* 指纹识别成功 -> 开锁（与人脸/密码开锁行为一致） */
static void Fp_Unlock(uint16_t id)
{
	uint32_t now = millis();

	if (g_cloud_opened != 0U) return;          /* 门已开，忽略 */
	if ((g_fp_last_ok_ms != 0U) &&
	    ((now - g_fp_last_ok_ms) < FP_RELOCK_COOLDOWN_MS)) return;
	/* 与人脸互相让位：任一把锁刚开过，另一把在冷却内不再触发 */
	if ((g_face_last_ok_ms != 0U) &&
	    ((now - g_face_last_ok_ms) < FACE_RELOCK_COOLDOWN_MS)) return;

	g_fp_last_ok_ms = now;
	Lock_Unlock();
	Buzzer_Success();
	TTS_Speak(TTS_FP_MATCH);                   /* 指纹验证成功，门已打开 */

	g_cloud_opened       = 1;                  /* 复用 3 秒自动落锁倒计时 */
	g_cloud_unlock_until = now + (uint32_t)UNLOCK_SECONDS * 1000U;
	g_unlock_count++;
	strcpy(g_unlock_method, "指纹开锁");
	ESP8266_RequestPublish();                  /* 上报平台：指纹开锁 */

	OLED_Clear();
	OLED_ShowCenter(0,  "指纹验证成功");
	OLED_ShowCenter(16, "指纹 ID");
	{
		char idbuf[8];
		uint8_t i = 0U;
		uint16_t v = id;
		if (v == 0U) { idbuf[i++] = '0'; }
		else
		{
			char tmp[5]; uint8_t n = 0U;
			while (v > 0U) { tmp[n++] = (char)('0' + (v % 10U)); v /= 10U; }
			while (n > 0U) idbuf[i++] = tmp[--n];
		}
		idbuf[i] = 0;
		OLED_ShowString16(48, 32, idbuf);
	}
}

/* AS608 事件回调：由 AS608_Task() 在主循环派发（不在中断上下文，可安全操作 OLED/TTS） */
static void FpResultHandler(AS608_Event event, uint16_t param)
{
	switch (event)
	{
	case AS608_EVT_MATCH_OK:
		Fp_Unlock(param);
		break;

	case AS608_EVT_READY:
		/* 握手成功，模块在线：不提示、不开锁，静默即可 */
		break;

	case AS608_EVT_ENROLL_STEP1:
		OLED_Clear();
		OLED_ShowCenter(16, "请按手指");
		OLED_ShowCenter(32, "正在录入指纹...");
		TTS_Speak(TTS_FP_START);
		break;

	case AS608_EVT_ENROLL_STEP2:
		OLED_Clear();
		OLED_ShowCenter(16, "请松开手指");
		OLED_ShowCenter(32, "然后再按一次");
		TTS_Speak(TTS_FP_AGAIN);
		break;

	case AS608_EVT_ENROLL_OK:
		OLED_Clear();
		OLED_ShowCenter(16, "指纹录入成功");
		OLED_ShowCenter(32, "ID 已保存");
		TTS_Speak(TTS_FP_OK);
		Delay_ms(1500);
		UI_ShowMain();
		break;

	case AS608_EVT_ENROLL_FAIL:
		OLED_Clear();
		OLED_ShowCenter(16, "指纹录入失败");
		OLED_ShowCenter(32, "请重试");
		TTS_Speak(TTS_FP_FAIL);
		Delay_ms(1500);
		UI_ShowMain();
		break;

	case AS608_EVT_ERASE_OK:
		OLED_Clear();
		OLED_ShowCenter(16, "指纹已全部删除");
		TTS_Speak(TTS_FP_DEL);
		Delay_ms(1500);
		UI_ShowMain();
		break;

	case AS608_EVT_ERASE_FAIL:
	case AS608_EVT_TIMEOUT:
		OLED_Clear();
		OLED_ShowCenter(16, "指纹模块无响应");
		OLED_ShowCenter(32, "检查接线/供电");
		TTS_Speak(TTS_FP_NONE);
		Delay_ms(1800);
		UI_ShowMain();
		break;

	case AS608_EVT_NOTFOUND:
		/* 上电握手失败：只在 OLED 角落提示一次，不打断主界面、不反复响 */
		TTS_Speak(TTS_FP_NONE);
		break;

	default:
		break;
	}
}

/* 长按 A：录入指纹（存到"当前模板数+1"这个 ID） */
static void Fp_Menu_Enroll(void)
{
	uint16_t id;

	if (!Pwd_Confirm("录入指纹", "输入管理密码")) return;

	id = (uint16_t)(AS608_GetTemplateCount() + 1U);
	if (id > 299U) id = 299U;    /* AS608 指纹库 300 枚，PageID 0~299 */
	if (AS608_StartEnroll(id) == 0U) return;   /* 忙，忽略 */

	OLED_Clear();
	OLED_ShowCenter(16, "准备录入指纹");
	OLED_ShowCenter(32, "ID");
}

/* 长按 C：清空全部指纹 */
static void Fp_Menu_DelAll(void)
{
	if (AS608_EraseAll() == 0U) return;
	OLED_Clear();
	OLED_ShowCenter(16, "正在清空指纹...");
}

/* A 键：录入人脸 */
static void Face_Menu_Enroll(void)
{
	if (!Pwd_Confirm("录入人脸", "输入管理密码")) return;

	OLED_Clear();
	OLED_ShowCenter(16, "请看摄像头");
	OLED_ShowCenter(32, "正在录入人脸...");
	TTS_Speak(TTS_FACE_ENROLL);
	TX510_SendEnroll();
}

/* B 键：主动识别一次 */
static void Face_Menu_Verify(void)
{
	OLED_Clear();
	OLED_ShowCenter(16, "人脸识别中...");
	TX510_SendVerify();
}

/* C 键：删除全部人脸 */
static void Face_Menu_DelAll(void)
{
	OLED_Clear();
	OLED_ShowCenter(16, "正在删除人脸...");
	TX510_SendDelAll();
}

/* 验证失败：计数，达到 3 次就锁定 */
static void DoFail(void)
{
	uint8_t left;

	g_ErrCnt++;
	ESP8266_RequestPublish(); /* 上报：密码错误次数 */
	Buzzer_Fail();
	TTS_Speak(TTS_PWD_ERR);   /* 密码错误，请重试 */
	Pwd_ClearInput();

	if (g_ErrCnt >= PWD_ERR_MAX)
	{
		DoLockout();
		return;
	}

	left = (uint8_t)(PWD_ERR_MAX - g_ErrCnt);
	UI_ShowFail(left);
	Delay_ms(1500);

	/* 错误处理期间人脸结果在队列里累积，回到主循环后会立刻派发。
	 * 这里刷新屏蔽，避免刚显示完"密码错误"就被人脸结果覆盖。 */
	g_face_block_until = millis() + FACE_PWD_BLOCK_MS;
	UI_ShowMain();
}

/* 锁定 30 秒，期间不响应键盘 */
static void DoLockout(void)
{
	uint8_t sec;

	Buzzer_Warn();
	TTS_Speak(TTS_LOCKED);    /* 错误次数过多，系统已锁定 */

	for (sec = LOCK_SECONDS; sec > 0; sec--)
	{
		UI_ShowLocked(sec);
		Delay_ms(1000);
	}

	g_ErrCnt = 0;
	ESP8266_RequestPublish();   /* 上报：错误计数已清零 */
	g_face_block_until = millis() + FACE_PWD_BLOCK_MS;  /* 锁定结束后同样屏蔽人脸 */
	UI_ShowMain();
}

/* ============================================================
 *                    修改密码
 * ============================================================ */

/**
 * 通用输入：在屏幕上显示 title / hint，让用户输 6 位密码
 * 返回 1 = 已按 # 确认，密码在 out 里；0 = 按 A 取消
 * 注意：这里不自动确认，必须按 # 才提交，方便输错后用 * 退格
 */
static uint8_t Pwd_Input(const char *title, const char *hint, char *out)
{
	uint8_t i;
	char    k;

	Pwd_ClearInput();
	OLED_Clear();
	OLED_ShowCenter(0,  title);
	OLED_ShowCenter(16, hint);
	OLED_ShowCenter(48, "#确认 A取消");
	UI_UpdateInput();

	while (1)
	{
		k = Key_Scan();
		if (k == 0) continue;

		Buzzer_KeyTone();

		if (k >= '0' && k <= '9')
		{
			if (g_InputCnt < PWD_LEN)
			{
				g_InputBuf[g_InputCnt++] = k;
				UI_UpdateInput();
			}
		}
		else if (k == '*')
		{
			if (g_InputCnt > 0)
			{
				g_InputCnt--;
				g_InputBuf[g_InputCnt] = 0;
			}
			UI_UpdateInput();
		}
		else if (k == 'A')
		{
			Pwd_ClearInput();
			return 0;               /* 取消 */
		}
		else if (k == '#')
		{
			if (g_InputCnt >= PWD_LEN) break;
		}
	}

	for (i = 0; i < PWD_LEN; i++) out[i] = g_InputBuf[i];
	out[PWD_LEN] = 0;
	return 1;
}

/**
 * 管理密码确认：录入人脸 / 录入指纹前必须通过
 * 返回 1 = 验证通过，可以继续录入；0 = 取消或密码错误（已回主界面）
 *
 * 注意：这里不增加 g_ErrCnt、不触发 30 秒锁定 —— 录入时输错密码
 * 不应该把正常的开门密码功能锁死。
 */
static uint8_t Pwd_Confirm(const char *title, const char *hint)
{
	char pwd[PWD_LEN + 1];

	TTS_Speak(TTS_INPUT_PWD);   /* 请输入六位密码 */
	if (!Pwd_Input(title, hint, pwd))
	{
		UI_ShowMain();
		return 0;               /* A 键取消 */
	}

	if (!Pwd_Equal(pwd, g_Password))
	{
		TTS_Speak(TTS_PWD_ERR);  /* 密码错误，请重试 */
		OLED_Clear();
		OLED_ShowCenter(16, "密码错误");
		OLED_ShowCenter(32, "无权限录入");
		Delay_ms(1500);
		UI_ShowMain();
		return 0;
	}

	/* 输密码期间人脸模块仍在自动识别，恢复主循环时可能有一帧积压的
	 * 识别结果，这里屏蔽几秒，避免刚验证完就莫名开锁、覆盖录入提示。 */
	g_face_block_until = millis() + FACE_PWD_BLOCK_MS;
	return 1;
}

/**
 * 修改密码：旧密码 -> 新密码 -> 再输一次 -> 存 Flash
 * 进入方式：待机界面按住 # 1.2 秒
 */
static void DoChangePwd(void)
{
	uint8_t i;
	char    oldpwd[PWD_LEN + 1];
	char    newpwd[PWD_LEN + 1];
	char    again[PWD_LEN + 1];

	/* ---- 第 1 步：验证旧密码 ---- */
	TTS_Speak(TTS_OLD_PWD);   /* 请输入旧密码 */
	if (!Pwd_Input("修改密码", "输入旧密码", oldpwd))
	{
		TTS_Speak(TTS_CANCEL);    /* 已取消修改 */
		UI_ShowMain();
		return;
	}

	if (!Pwd_Equal(oldpwd, g_Password))
	{
		TTS_Speak(TTS_OLD_ERR);   /* 旧密码错误 */
		OLED_Clear();
		OLED_ShowCenter(16, "修改密码");
		OLED_ShowCenter(32, "旧密码错误");
		Delay_ms(1500);
		UI_ShowMain();
		return;
	}

	/* ---- 第 2 步：输入新密码 ---- */
	TTS_Speak(TTS_NEW_PWD);   /* 请输入新密码 */
	if (!Pwd_Input("修改密码", "输入新密码", newpwd))
	{
		TTS_Speak(TTS_CANCEL);    /* 已取消修改 */
		UI_ShowMain();
		return;
	}

	/* ---- 第 3 步：再输一次 ---- */
	TTS_Speak(TTS_AGAIN_PWD); /* 请再次输入新密码 */
	if (!Pwd_Input("修改密码", "再次输入新密码", again))
	{
		TTS_Speak(TTS_CANCEL);    /* 已取消修改 */
		UI_ShowMain();
		return;
	}

	if (!Pwd_Equal(newpwd, again))
	{
		TTS_Speak(TTS_NOT_MATCH); /* 两次输入不一致 */
		OLED_Clear();
		OLED_ShowCenter(16, "修改密码");
		OLED_ShowCenter(32, "两次不一致");
		Delay_ms(1500);
		UI_ShowMain();
		return;
	}

	/* ---- 第 4 步：写进 Flash，断电也记得 ---- */
	for (i = 0; i < PWD_LEN; i++) g_Password[i] = newpwd[i];
	g_Password[PWD_LEN] = 0;

	OLED_Clear();
	OLED_ShowCenter(16, "修改密码");
	if (Pwd_Save(g_Password, PWD_LEN))
	{
		OLED_ShowCenter(32, "密码已保存");
		TTS_Speak(TTS_SAVED);     /* 密码修改成功 */
	}
	else
	{
		OLED_ShowCenter(32, "保存失败");
		TTS_Speak(TTS_SAVE_ERR);  /* 密码保存失败 */
	}
	Delay_ms(1500);

	UI_ShowMain();
}

/**
 * 语音自检：只用来排查「接了线却听不到声音」
 * 上电时按住 D 键不放就会进来，正常使用不会触发。
 * 屏幕先提示 9600、再用 115200 各播一遍相同的测试音，
 * 哪个波特率能出声，模块的出厂波特率就是哪个。
 */
static void DoTtsSelfTest(void)
{
	uint8_t round;

	for (round = 0; round < 2; round++)
	{
		/* ---- 第一遍：9600 ---- */
		TTS_InitBaud(9600);
		OLED_Clear();
		OLED_ShowString16(0, 0,  "TTS SELFTEST");
		OLED_ShowString16(0, 16, "BAUD 9600");
		OLED_ShowString16(0, 32, "LISTEN...");
		Delay_ms(400);
		TTS_Speak(TTS_TEST);
		Delay_ms(2600);

		/* ---- 第二遍：115200 ---- */
		TTS_InitBaud(115200);
		OLED_Clear();
		OLED_ShowString16(0, 0,  "TTS SELFTEST");
		OLED_ShowString16(0, 16, "BAUD 115200");
		OLED_ShowString16(0, 32, "LISTEN...");
		Delay_ms(400);
		TTS_Speak(TTS_TEST);
		Delay_ms(2600);
	}

	TTS_Init();                 /* 自检完恢复默认波特率，接着正常开机 */
}

/* ============================================================
 *                        主函数
 * ============================================================ */
int main(void)
{
	char     key;
	uint16_t ms;

	/* 1. 初始化各模块（延时和 OLED 要先初始化） */
	Delay_Init();
	ESP8266_Tick_Init();    /* TIM2 提供 millis() 时基，WiFi 驱动要用 */
	Buzzer_Init();
	Lock_Init();
	Key_Init();
	OLED_Init();
	TTS_Init();             /* SYN6288 语音：软件串口 TX(PB14)，9600 */

	Lock_Relock();          /* 上电先确保门是锁着的 */

	/* HLK-TX510 人脸模块（USART1 PA9/PA10, 115200），注册结果回调 */
	TX510_SetResultHandler(FaceResultHandler);
	TX510_Init();

	/* AS608 指纹模块（软件串口 PB0 RX / PB5 TX, 57600），注册事件回调 */
	AS608_SetHandler(FpResultHandler);
	AS608_Init();

	/* WiFi / ThingsCloud：注册云端命令 + 属性回调后启动（ESP 用 USART3 PB10/PB11） */
	ESP8266_SetCommandHandler(CloudCmdHandler);
	ESP8266_SetAttrSetHandler(CloudAttrSetHandler);  /* 物模型 door_ctrl（推/Switch） */
	ESP8266_SetAttrFillCallback(CloudFillDoorAttrs); /* 发送前填充门禁属性 */
	ESP8266_Init();
	ESP8266_RequestPublish();   /* 上电后请求首帧上报，让平台立刻出现门禁属性 */

	/* 上电时按住 D 键不放 -> 语音自检（排查没声音专用，正常开机不会触发） */
	if (Key_IsDown('D'))
	{
		DoTtsSelfTest();
	}

	/* 2. 从 Flash 读密码，读不到就用默认的 */
	if (!Pwd_Load(g_Password, PWD_LEN))
	{
		for (key = 0; key < PWD_LEN; key++) g_Password[key] = DEFAULT_PWD[key];
		g_Password[PWD_LEN] = 0;
	}

	/* 3. 开机画面 */
	OLED_Clear();
	OLED_ShowCenter(0,  "门禁密码锁");
	OLED_ShowCenter(16, "请输入密码");
	OLED_ShowCenter(32, "长按#改密码");
	Delay_ms(900);
	TTS_Speak(TTS_WELCOME);   /* 欢迎使用智能密码门锁 */
	Delay_ms(600);

	g_InputCnt = 0;
	g_ErrCnt   = 0;
	UI_ShowMain();

	/* 4. 主循环：一直扫描键盘 + 维护 WiFi 连接 */
	while (1)
	{
		ESP8266_Task(millis());      /* WiFi 状态机 + 云端命令解析（非阻塞） */
		CloudUnlock_Maintain();      /* 云端/人脸/指纹开锁 3 秒到 -> 自动落锁 */
		TX510_Task(millis());        /* 人脸模块：收结果、配置、超时管理 */
		AS608_Task(millis());        /* 指纹模块：握手/自动识别/录入状态机 */

		/* 0xC4 查询人脸的超时兜底：部分固件不支持该命令、不会应答。
		 * 超过 2 秒没回就显示"查询失败"，但指纹数量照常显示。 */
		if ((s_query_pending != 0U) && ((millis() - s_query_ms) > 2000UL))
		{
			s_query_pending = 0U;
			UI_ShowEnrolled(0U);
			Delay_ms(3000);
			UI_ShowMain();
			continue;
		}

		key = Key_Scan();
		if (key == 0) continue;

		Buzzer_KeyTone();          /* 按键音（默认已在 buzzer.h 里关闭） */

		/* 只有"正在输密码"的按键（数字 / * / #）才临时屏蔽人脸自动开锁，
		 * 防止输密码时脸凑近摄像头触发开锁、覆盖密码提示。
		 * A/B/C/D 是功能键，不应该影响人脸开锁：
		 * 旧版对任何按键都屏蔽 8 秒 —— 按一下 D 看系统信息、或者不小心碰一下
		 * 键盘，接下来 8 秒刷脸都不开门，表现就是"人脸时好时坏"。
		 * B 键是主动刷脸，下面会单独解除屏蔽。 */
		if (((key >= '0') && (key <= '9')) || (key == '*') || (key == '#'))
		{
			g_face_block_until = millis() + FACE_PWD_BLOCK_MS;
		}

		if (key >= '0' && key <= '9')
		{
			/* 数字键：存进缓冲，最多 6 位 */
			if (g_InputCnt < PWD_LEN)
			{
				g_InputBuf[g_InputCnt] = key;
				g_InputCnt++;
				UI_UpdateInput();
			}

			/* 输满 6 位自动验证 */
			if (g_InputCnt >= PWD_LEN)
			{
				Delay_ms(120);
				Pwd_Verify();
			}
		}
		else if (key == '*')
		{
			/* 退格：删掉最后一位 */
			if (g_InputCnt > 0)
			{
				g_InputCnt--;
				g_InputBuf[g_InputCnt] = 0;
			}
			UI_UpdateInput();
		}
		else if (key == '#')
		{
			if (g_InputCnt == 0)
			{
				/* 空输入时长按 # -> 修改密码 */
				ms = 0;
				while (Key_IsDown('#') && ms < LONGPRESS_MS + 300)
				{
					Delay_ms(50);
					ms += 50;
				}

				if (ms >= LONGPRESS_MS)
				{
					DoChangePwd();
					continue;
				}
			}
			else if (g_InputCnt >= PWD_LEN)
			{
				Pwd_Verify();
			}
		}
		else if (key == 'A')
		{
			/* 长按 A -> 录入指纹；短按 A -> 原功能（清输入 / 录人脸）*/
			ms = 0;
			while (Key_IsDown('A') && ms < LONGPRESS_MS + 300)
			{
				Delay_ms(50);
				ms += 50;
			}
			if (ms >= LONGPRESS_MS)
			{
				Fp_Menu_Enroll();       /* 长按：录入指纹 */
				continue;
			}
			/* 短按 */
			if (g_InputCnt > 0)
			{
				Pwd_ClearInput();       /* 有输入 -> 全部清空 */
				UI_UpdateInput();
			}
			else
			{
				Face_Menu_Enroll();     /* 没输入 -> 录入人脸 */
			}
		}
		else if (key == 'B')
		{
			g_face_block_until = 0U;    /* 主动刷脸：解除密码操作带来的屏蔽 */
			Face_Menu_Verify();         /* 人脸识别一次 */
		}
		else if (key == 'C')
		{
			/* 长按 C -> 清空指纹；短按 C -> 删除全部人脸 */
			ms = 0;
			while (Key_IsDown('C') && ms < LONGPRESS_MS + 300)
			{
				Delay_ms(50);
				ms += 50;
			}
			if (ms >= LONGPRESS_MS)
			{
				Fp_Menu_DelAll();       /* 长按：清空指纹 */
			}
			else
			{
				Face_Menu_DelAll();     /* 短按：删除全部人脸 */
			}
		}
		else if (key == 'D')
		{
			/* 长按 D -> 查看已录入人脸/指纹；短按 -> 系统信息 */
			ms = 0;
			while (Key_IsDown('D') && ms < LONGPRESS_MS + 300)
			{
				Delay_ms(50);
				ms += 50;
			}
			if (ms >= LONGPRESS_MS)
			{
				OLED_Clear();
				OLED_ShowCenter(16, "查询中...");
				/* 异步发 0xC4：结果在 FaceResultHandler 里显示；
				 * 不应答则由主循环的 2 秒超时兜底显示（部分固件不支持此命令） */
				s_query_ms      = millis();
				s_query_pending = 1U;
				TX510_SendQueryUsers();
			}
			else
			{
				UI_ShowInfo();
			}
		}
	}
}
