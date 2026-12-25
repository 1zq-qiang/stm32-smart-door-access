# -*- coding: utf-8 -*-
"""
check_ui.py —— 静态检查界面文案：
 1) main.c 里每个中文字符是否都在 oledfont.c 字库里
 2) 每条 OLED_ShowCenter 文案是否 <= 8 个字（128px / 16px）
 3) 每条 OLED_ShowString16(x, ...) 是否 x + 字数*16 <= 128
"""
import io, os, re

ROOT = r"C:\Users\zq285\Music\新建文件夹 (2)\2-2 STM32密码门锁"
main_c = io.open(os.path.join(ROOT, "User", "main.c"), encoding="utf-8-sig").read()
font_c = io.open(os.path.join(ROOT, "Hardware", "oledfont.c"), encoding="utf-8-sig").read()

font_codes = set(int(m, 16) for m in re.findall(r"\{0x([0-9A-Fa-f]{4}),", font_c))

issues = []

# ---- 1. 逐条检查 OLED_ShowCenter ----
for m in re.finditer(r'OLED_ShowCenter\(\s*\d+\s*,\s*"([^"]+)"\s*\)', main_c):
    s = m.group(1)
    if len(s) > 8:
        issues.append("超屏(>8字): 「%s」 共 %d 字" % (s, len(s)))
    for ch in s:
        if ord(ch) > 127 and ord(ch) not in font_codes:
            issues.append("缺字: 「%s」里的 '%s' (U+%04X)" % (s, ch, ord(ch)))

# ---- 2. OLED_ShowString16(x, y, "...") ----
for m in re.finditer(r'OLED_ShowString16\(\s*(\d+)\s*,\s*\d+\s*,\s*"([^"]+)"\s*\)', main_c):
    x, s = int(m.group(1)), m.group(2)
    if x + len(s) * 16 > 128:
        issues.append("超宽: 「%s」 x=%d 需要 %dpx" % (s, x, x + len(s) * 16))
    for ch in s:
        if ord(ch) > 127 and ord(ch) not in font_codes:
            issues.append("缺字: 「%s」里的 '%s'" % (s, ch))

# ---- 3. 所有中文文案汇总 ----
all_text = re.findall(r'"([^"\\]*)"', main_c)
cn_chars = set()
for t in all_text:
    for ch in t:
        if ord(ch) > 127:
            cn_chars.add(ch)

missing = [("%s(U+%04X)" % (c, ord(c))) for c in sorted(cn_chars) if ord(c) not in font_codes]

print("用到的汉字 %d 个，字库共 %d 个字符" % (len(cn_chars), len(font_codes)))
if missing:
    print("字库缺失:", " ".join(missing))
else:
    print("字库覆盖完整：所有界面文案的字都能显示")

if issues:
    print("\n发现 %d 个问题：" % len(issues))
    for i in issues:
        print("  -", i)
else:
    print("布局检查通过：无超屏、无超宽")
