# -*- coding: utf-8 -*-
"""apply_fix.py —— 一次改完：蜂鸣器静音、舵机文件加进工程、全部源文件补 UTF-8 BOM"""
import io, os, re, glob

ROOT = r"C:\Users\zq285\Music\新建文件夹 (2)\2-2 STM32密码门锁"

# ---------- 1. main.c：删掉开机音、锁定结束音、位数不足音 ----------
p_main = os.path.join(ROOT, "User", "main.c")
s = io.open(p_main, encoding="utf-8-sig").read()

# 开机那一声 Buzzer_Beep(80) 去掉
s = re.sub(r"\t*Buzzer_Beep\(80\);\s*\n", "", s)
# 锁定结束那一声 Buzzer_Beep(200) 去掉
s = re.sub(r"(\tg_ErrCnt = 0;)\s*\n\s*Buzzer_Beep\(200\);", r"\1", s)
# 「# 位数不够」的两声短音去掉
s = re.sub(r"\t*Buzzer_Beep\(150\);\s*\n\s*Delay_ms\(100\);\s*\n\s*Buzzer_Beep\(150\);",
           r"\t\t\t\t/* 位数不够：不发声，屏幕上没填满的格子看得出来 */", s)

io.open(p_main, "w", encoding="utf-8-sig", newline="\n").write(s)
print("main.c 已静音处理，剩余直接调用 Beep 的行数:", len(re.findall(r"Buzzer_Beep\(", s)))

# ---------- 2. uvprojx：把 servo.c / servo.h 加进 Hardware 分组 ----------
p_proj = os.path.join(ROOT, "Project.uvprojx")
x = io.open(p_proj, encoding="utf-8").read()
if "servo.c" not in x:
    old = """            <File>
              <FileName>lock.h</FileName>
              <FileType>5</FileType>
              <FilePath>.\\Hardware\\lock.h</FilePath>
            </File>"""
    new = old + """
            <File>
              <FileName>servo.c</FileName>
              <FileType>1</FileType>
              <FilePath>.\\Hardware\\servo.c</FilePath>
            </File>
            <File>
              <FileName>servo.h</FileName>
              <FileType>5</FileType>
              <FilePath>.\\Hardware\\servo.h</FilePath>
            </File>"""
    assert old in x, "没找到 lock.h 的 File 块"
    x = x.replace(old, new)
    io.open(p_proj, "w", encoding="utf-8", newline="\n").write(x)
    print("uvprojx 已加入 servo.c / servo.h")
else:
    print("uvprojx 已有 servo，跳过")

# ---------- 3. 所有源码补 UTF-8 BOM（AC5 必须） ----------
files = [os.path.join(ROOT, "User", "main.c")] + glob.glob(os.path.join(ROOT, "Hardware", "*.c")) \
        + glob.glob(os.path.join(ROOT, "Hardware", "*.h"))
for f in files:
    t = io.open(f, encoding="utf-8-sig").read()
    io.open(f, "w", encoding="utf-8-sig", newline="\n").write(t)

# 校验每个文件头 3 字节
for f in files:
    b = open(f, "rb").read(3)
    if b != b"\xef\xbb\xbf":
        print("BOM 缺失:", f)
print("完成，已处理 %d 个源文件" % len(files))
