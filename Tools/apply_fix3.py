# -*- coding: utf-8 -*-
"""apply_fix3.py —— 把 flash.c/flash.h 加进工程，并给所有源码补 UTF-8 BOM"""
import io, os, glob

ROOT = r"C:\Users\zq285\Music\新建文件夹 (2)\2-2 STM32密码门锁"

# ---------- 1. uvprojx 加入 flash.c / flash.h ----------
p_proj = os.path.join(ROOT, "Project.uvprojx")
x = io.open(p_proj, encoding="utf-8").read()
if "<FileName>flash.c</FileName>" not in x:
    old = """            <File>
              <FileName>servo.h</FileName>
              <FileType>5</FileType>
              <FilePath>.\\Hardware\\servo.h</FilePath>
            </File>"""
    new = old + """
            <File>
              <FileName>flash.c</FileName>
              <FileType>1</FileType>
              <FilePath>.\\Hardware\\flash.c</FilePath>
            </File>
            <File>
              <FileName>flash.h</FileName>
              <FileType>5</FileType>
              <FilePath>.\\Hardware\\flash.h</FilePath>
            </File>"""
    assert old in x, "没找到 servo.h 的 File 块"
    x = x.replace(old, new)
    io.open(p_proj, "w", encoding="utf-8", newline="\n").write(x)
    print("uvprojx 已加入 flash.c / flash.h")
else:
    print("uvprojx 已有 flash，跳过")

# ---------- 2. 所有源码补 BOM ----------
files = [os.path.join(ROOT, "User", "main.c")] + \
        glob.glob(os.path.join(ROOT, "Hardware", "*.c")) + \
        glob.glob(os.path.join(ROOT, "Hardware", "*.h"))
for f in files:
    t = io.open(f, encoding="utf-8-sig").read()
    io.open(f, "w", encoding="utf-8-sig", newline="\n").write(t)

bad = [f for f in files if open(f, "rb").read(3) != b"\xef\xbb\xbf"]
print("BOM 处理 %d 个文件，缺 BOM: %s" % (len(files), bad if bad else "无"))
