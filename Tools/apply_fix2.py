# -*- coding: utf-8 -*-
"""apply_fix2.py —— 清理空 else 分支与旧注释"""
import io, os

p = r"C:\Users\zq285\Music\新建文件夹 (2)\2-2 STM32密码门锁\User\main.c"
s = io.open(p, encoding="utf-8-sig").read()

s = s.replace("/* # 键：确认（位数不够就只响两声短音提示） */",
              "/* # 键：确认（位数不够就不验证、也不发声） */")
s = s.replace("Buzzer_KeyTone();          /* 每按一下都\u201c嘀\u201d一声 */",
              "Buzzer_KeyTone();          /* 按键音（默认已在 buzzer.h 里关闭） */")

empty_else = ("\t\t\telse\n"
              "\t\t\t{\n"
              "\t\t\t\t/* 位数不够：不发声，屏幕上没填满的格子看得出来 */\n"
              "\t\t\t}\n")
note = "\t\t\t/* 位数不够：不验证、不发声，屏幕上没填满的格子看得出来 */\n"
if empty_else in s:
    s = s.replace(empty_else, note)
    print("空 else 分支已合并为注释")
else:
    print("空 else 未匹配，保持原样")

io.open(p, "w", encoding="utf-8-sig", newline="\n").write(s)
print("done")
