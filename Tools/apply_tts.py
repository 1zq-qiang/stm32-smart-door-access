# -*- coding: utf-8 -*-
"""apply_tts.py —— 把语音播报接进 main.c，把 syn6288/tts_text 加进工程，补 BOM"""
import io, os, glob

ROOT = r"C:\Users\zq285\Music\新建文件夹 (2)\2-2 STM32密码门锁"
MAIN = os.path.join(ROOT, "User", "main.c")
PROJ = os.path.join(ROOT, "Project.uvprojx")

s = io.open(MAIN, encoding="utf-8-sig").read()
edits = []


def rep(old, new, expect=1, tag=""):
    global s
    c = s.count(old)
    assert c == expect, "替换失败[%s]：找到 %d 处（期望 %d）" % (tag, c, expect)
    s = s.replace(old, new)
    edits.append(tag)


# 1. 头文件
rep('#include "flash.h"\n',
    '#include "flash.h"\n#include "syn6288.h"\n#include "tts_text.h"\n', tag="include")

# 2. 初始化
rep("\tKey_Init();\n\tOLED_Init();\n",
    "\tKey_Init();\n\tOLED_Init();\n\tTTS_Init();             /* SYN6288 语音：USART1，PA9 发 / PA10 收 */\n",
    tag="init")

# 3. 开机播报
rep('\tOLED_ShowCenter(32, "长按#改密码");\n\tDelay_ms(1200);\n',
    '\tOLED_ShowCenter(32, "长按#改密码");\n\tDelay_ms(900);\n\tTTS_Speak(TTS_WELCOME);   /* 欢迎使用智能密码门锁 */\n\tDelay_ms(600);\n',
    tag="boot")

# 4. 开锁播报
rep("\tLock_Unlock();\n\tBuzzer_Success();\n",
    "\tLock_Unlock();\n\tBuzzer_Success();\n\tTTS_Speak(TTS_PWD_OK);    /* 密码正确，门已打开 */\n",
    tag="unlock")

# 5. 自动落锁播报
rep("\tLock_Relock();\n\n\tOLED_Clear();\n\tOLED_ShowCenter(16, \"自动落锁\");\n",
    "\tLock_Relock();\n\tTTS_Speak(TTS_RELOCK);    /* 门已自动上锁 */\n\n\tOLED_Clear();\n\tOLED_ShowCenter(16, \"自动落锁\");\n",
    tag="relock")

# 6. 密码错误播报
rep("\tg_ErrCnt++;\n\tBuzzer_Fail();\n\tPwd_ClearInput();\n",
    "\tg_ErrCnt++;\n\tBuzzer_Fail();\n\tTTS_Speak(TTS_PWD_ERR);   /* 密码错误，请重试 */\n\tPwd_ClearInput();\n",
    tag="fail")

# 7. 锁定播报
rep("\tBuzzer_Warn();\n\n\tfor (sec = LOCK_SECONDS; sec > 0; sec--)\n",
    "\tBuzzer_Warn();\n\tTTS_Speak(TTS_LOCKED);    /* 错误次数过多，系统已锁定 */\n\n\tfor (sec = LOCK_SECONDS; sec > 0; sec--)\n",
    tag="locked")

# 8. 改密三步的提示（在 Pwd_Input 调用前播）
rep("\t/* ---- 第 1 步：验证旧密码 ---- */\n\tif (!Pwd_Input(\"修改密码\", \"输入旧密码\", oldpwd))\n",
    "\t/* ---- 第 1 步：验证旧密码 ---- */\n\tTTS_Speak(TTS_OLD_PWD);   /* 请输入旧密码 */\n\tif (!Pwd_Input(\"修改密码\", \"输入旧密码\", oldpwd))\n",
    tag="step1")

rep("\t/* ---- 第 2 步：输入新密码 ---- */\n\tif (!Pwd_Input(\"修改密码\", \"输入新密码\", newpwd))\n",
    "\t/* ---- 第 2 步：输入新密码 ---- */\n\tTTS_Speak(TTS_NEW_PWD);   /* 请输入新密码 */\n\tif (!Pwd_Input(\"修改密码\", \"输入新密码\", newpwd))\n",
    tag="step2")

rep("\t/* ---- 第 3 步：再输一次 ---- */\n\tif (!Pwd_Input(\"修改密码\", \"再次输入新密码\", again))\n",
    "\t/* ---- 第 3 步：再输一次 ---- */\n\tTTS_Speak(TTS_AGAIN_PWD); /* 请再次输入新密码 */\n\tif (!Pwd_Input(\"修改密码\", \"再次输入新密码\", again))\n",
    tag="step3")

# 9. 三个「取消」分支都播一句「已取消修改」
rep("\t{\n\t\tUI_ShowMain();\n\t\treturn;\n\t}\n",
    "\t{\n\t\tTTS_Speak(TTS_CANCEL);    /* 已取消修改 */\n\t\tUI_ShowMain();\n\t\treturn;\n\t}\n",
    expect=3, tag="cancel")

# 10. 旧密码错误
rep('\tif (!Pwd_Equal(oldpwd, g_Password))\n\t{\n\t\tOLED_Clear();\n',
    '\tif (!Pwd_Equal(oldpwd, g_Password))\n\t{\n\t\tTTS_Speak(TTS_OLD_ERR);   /* 旧密码错误 */\n\t\tOLED_Clear();\n',
    tag="olderr")

# 11. 两次不一致
rep('\tif (!Pwd_Equal(newpwd, again))\n\t{\n\t\tOLED_Clear();\n',
    '\tif (!Pwd_Equal(newpwd, again))\n\t{\n\t\tTTS_Speak(TTS_NOT_MATCH); /* 两次输入不一致 */\n\t\tOLED_Clear();\n',
    tag="notmatch")

# 12. 保存结果
rep('\tif (Pwd_Save(g_Password, PWD_LEN))\n\t{\n\t\tOLED_ShowCenter(32, "密码已保存");\n\t}\n\telse\n\t{\n\t\tOLED_ShowCenter(32, "保存失败");\n\t}\n',
    '\tif (Pwd_Save(g_Password, PWD_LEN))\n\t{\n\t\tOLED_ShowCenter(32, "密码已保存");\n\t\tTTS_Speak(TTS_SAVED);     /* 密码修改成功 */\n\t}\n\telse\n\t{\n\t\tOLED_ShowCenter(32, "保存失败");\n\t\tTTS_Speak(TTS_SAVE_ERR);  /* 密码保存失败 */\n\t}\n',
    tag="saved")

# 13. 预留功能页统一播「模块未接入」
rep('\tOLED_ShowCenter(32, line);\n\tDelay_ms(2000);\n',
    '\tOLED_ShowCenter(32, line);\n\tTTS_Speak(TTS_NO_MODULE);   /* 模块未接入，敬请期待 */\n\tDelay_ms(2000);\n',
    tag="todo")

io.open(MAIN, "w", encoding="utf-8-sig", newline="\n").write(s)
print("main.c 已接入语音，共改 %d 处: %s" % (len(edits), " / ".join(edits)))

# ---------- uvprojx：加入 syn6288.c / syn6288.h / tts_text.h ----------
x = io.open(PROJ, encoding="utf-8").read()
if "<FileName>syn6288.c</FileName>" not in x:
    old = """            <File>
              <FileName>flash.h</FileName>
              <FileType>5</FileType>
              <FilePath>.\\Hardware\\flash.h</FilePath>
            </File>"""
    new = old + """
            <File>
              <FileName>syn6288.c</FileName>
              <FileType>1</FileType>
              <FilePath>.\\Hardware\\syn6288.c</FilePath>
            </File>
            <File>
              <FileName>syn6288.h</FileName>
              <FileType>5</FileType>
              <FilePath>.\\Hardware\\syn6288.h</FilePath>
            </File>
            <File>
              <FileName>tts_text.h</FileName>
              <FileType>5</FileType>
              <FilePath>.\\Hardware\\tts_text.h</FilePath>
            </File>"""
    assert old in x, "没找到 flash.h 的 File 块"
    x = x.replace(old, new)
    io.open(PROJ, "w", encoding="utf-8", newline="\n").write(x)
    print("uvprojx 已加入 syn6288.c / syn6288.h / tts_text.h")
else:
    print("uvprojx 已有 syn6288，跳过")

# ---------- 补 BOM ----------
files = [MAIN] + glob.glob(os.path.join(ROOT, "Hardware", "*.c")) + glob.glob(os.path.join(ROOT, "Hardware", "*.h"))
for f in files:
    t = io.open(f, encoding="utf-8-sig").read()
    io.open(f, "w", encoding="utf-8-sig", newline="\n").write(t)
bad = [f for f in files if open(f, "rb").read(3) != b"\xef\xbb\xbf"]
print("BOM 处理 %d 个文件，缺 BOM: %s" % (len(files), bad if bad else "无"))
