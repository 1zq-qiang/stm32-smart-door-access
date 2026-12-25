# -*- coding: utf-8 -*-
"""apply_selftest.py —— 给 main.c 加「上电按住 D 键 -> 语音自检」分支"""
import io

MAIN = r"C:\Users\zq285\Music\新建文件夹 (2)\2-2 STM32密码门锁\User\main.c"
s = io.open(MAIN, encoding="utf-8-sig").read()
n = []


def rep(old, new, tag=""):
    global s
    assert s.count(old) == 1, "锚点[%s] 命中 %d 处" % (tag, s.count(old))
    s = s.replace(old, new)
    n.append(tag)


# 1. 函数声明
rep("static uint8_t Pwd_Input(const char *title, const char *hint, char *out);\nstatic void DoChangePwd(void);\n",
    "static uint8_t Pwd_Input(const char *title, const char *hint, char *out);\n"
    "static void DoChangePwd(void);\n"
    "static void DoTtsSelfTest(void);\n", "声明")

# 2. 函数定义（插在主函数之前）
FUNC = '''/**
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

'''

anchor = """/* ============================================================
 *                        主函数
 * ============================================================ */
int main(void)"""
rep(anchor, FUNC + anchor, "函数体")

# 3. 开机入口检测
rep("\tLock_Relock();          /* 上电先确保门是锁着的 */\n",
    "\tLock_Relock();          /* 上电先确保门是锁着的 */\n"
    "\n"
    "\t/* 上电时按住 D 键不放 -> 语音自检（排查没声音专用，正常开机不会触发） */\n"
    "\tif (Key_IsDown('D'))\n"
    "\t{\n"
    "\t\tDoTtsSelfTest();\n"
    "\t}\n", "入口")

io.open(MAIN, "w", encoding="utf-8-sig", newline="\n").write(s)
print("main.c 已加入语音自检入口：%s" % " / ".join(n))
