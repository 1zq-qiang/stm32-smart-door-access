# -*- coding: utf-8 -*-
"""
preview_ui.py —— 离线验证 OLED 界面
1) 检查界面里每个字是否都在字库里（防止屏幕上出现空白/方框）
2) 检查每一行是否超出 128 像素宽
3) 把全部界面画成图片，上板前先看效果
"""
import os, re
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
HW = os.path.normpath(os.path.join(HERE, "..", "Hardware"))
OUT = os.path.normpath(os.path.join(HERE, "..", "Documents"))

# ---------- 解析 oledfont.c ----------
font = {}
txt = open(os.path.join(HW, "oledfont.c"), encoding="utf-8").read()
for m in re.finditer(r"\{0x([0-9A-Fa-f]{4}),\s*\{([^}]*)\}\}", txt):
    code = int(m.group(1), 16)
    data = [int(b, 16) for b in re.findall(r"0x([0-9A-Fa-f]{2})", m.group(2))]
    if len(data) == 32:
        font[code] = data
print("字库字符数:", len(font))

# ---------- 界面描述（与 main.c 完全一致） ----------
# 每项: (标题, [(y, x模式, 文本)], 已输入位数或 None)
#   "C" = 居中；"M" = 6 个密码格子；"F"/"F2"/"F3"/"F4" = 固定 x
SCREENS = [
    ("开机画面", [
        (0,  "C", "门禁密码锁"),
        (16, "C", "请输入密码"),
        (32, "C", "长按#改密码"),
    ], None),

    ("主界面（已输入 3 位）", [
        (0,  "C", "门禁密码锁"),
        (16, "C", "输入6位密码"),
        (32, "M", ""),
        (48, "C", "#确认 *删除"),
    ], 3),

    ("验证成功（倒计时 3 秒）", [
        (0,  "C", "验证成功"),
        (16, "C", "门锁已开"),
        (32, "F", "3秒后落锁"),
    ], None),

    ("验证失败（剩余 2 次）", [
        (0,  "C", "验证失败"),
        (16, "C", "密码错误"),
        (32, "F2", "剩余2次"),
        (48, "C", "#重试"),
    ], None),

    ("锁定中（剩 30 秒）", [
        (0,  "C", "系统锁定"),
        (16, "F3", "密码错误3次"),
        (32, "C", "请等待"),
        (48, "F4", "30秒"),
    ], None),

    ("修改密码 · 输入旧密码", [
        (0,  "C", "修改密码"),
        (16, "C", "输入旧密码"),
        (32, "M", ""),
        (48, "C", "#确认 A取消"),
    ], 0),

    ("修改密码 · 输入新密码", [
        (0,  "C", "修改密码"),
        (16, "C", "输入新密码"),
        (32, "M", ""),
        (48, "C", "#确认 A取消"),
    ], 3),

    ("修改密码 · 再次输入", [
        (0,  "C", "修改密码"),
        (16, "C", "再次输入新密码"),
        (32, "M", ""),
        (48, "C", "#确认 A取消"),
    ], 6),

    ("修改密码 · 两次不一致", [
        (16, "C", "修改密码"),
        (32, "C", "两次不一致"),
    ], None),

    ("修改密码 · 已保存", [
        (16, "C", "修改密码"),
        (32, "C", "密码已保存"),
    ], None),

    ("A 键 · 指纹录入（预留）", [
        (16, "C", "指纹录入"),
        (32, "C", "模块未接入"),
    ], None),

    ("D 键 · 系统信息", [
        (0,  "C", "系统信息"),
        (16, "C", "密码6位"),
        (32, "C", "锁定3次"),
        (48, "C", "长按#改密"),
    ], None),
]


def layout_x(mode, s):
    n = len(s)
    if mode == "C":
        n = min(n, 8)
        return (128 - n * 16) // 2
    if mode == "F":
        return 24
    if mode == "F2":
        return 32
    if mode == "F3":
        return 16
    if mode == "F4":
        return 40
    return 0


# ---------- 检查 ----------
problems = []
for name, rows, _ in SCREENS:
    for y, mode, s in rows:
        if mode == "M":
            if 16 + 6 * 16 > 128:
                problems.append("%s: 密码格子超出屏幕" % name)
            continue
        x0 = layout_x(mode, s)
        if x0 < 0 or x0 + len(s) * 16 > 128:
            problems.append("%s: 第 %d 行 x=%d 宽 %d 超出屏幕" % (name, y, x0, len(s) * 16))
        miss = [ch for ch in s if ord(ch) not in font]
        if miss:
            problems.append("%s: 第 %d 行缺字 %s" % (name, y, "".join(miss)))

print("布局/缺字检查:", "全部通过" if not problems else "\n  ".join([""] + problems))

# ---------- 画图 ----------
def draw_char(dst, x, y, code):
    data = font.get(code)
    if data is None:
        return
    px = dst.load()
    for page in range(2):
        for col in range(16):
            b = data[page * 16 + col]
            for bit in range(8):
                if (b >> bit) & 1:
                    px[x + col, y + page * 8 + bit] = (140, 220, 255)


def draw_screen(dst, rows, input_cnt):
    for y, mode, s in rows:
        if mode == "M":
            for i in range(6):
                ch = "*" if (input_cnt is not None and i < input_cnt) else "_"
                draw_char(dst, 16 + i * 16, y, ord(ch))
            continue
        x = layout_x(mode, s)
        for ch in s:
            draw_char(dst, x, y, ord(ch))
            x += 16


SCALE = 3
SW, SH = 128 * SCALE, 64 * SCALE
GAP_X, GAP_Y = 60, 76
cols = 2
rows_n = (len(SCREENS) + cols - 1) // cols
W = GAP_X + cols * (SW + 50)
H = 74 + rows_n * (SH + GAP_Y)
canvas = Image.new("RGB", (W, H), (16, 18, 22))
d = ImageDraw.Draw(canvas)

title_font = ImageFont.truetype(r"C:\Windows\Fonts\simhei.ttf", 22)

for idx, (name, rws, input_cnt) in enumerate(SCREENS):
    c = idx % cols
    r = idx // cols
    ox = GAP_X + c * (SW + 50)
    oy = 64 + r * (SH + GAP_Y)

    small = Image.new("RGB", (128, 64), (4, 6, 8))
    draw_screen(small, rws, input_cnt)
    small = small.resize((SW, SH), Image.NEAREST)
    canvas.paste(small, (ox, oy))
    d.rectangle([ox - 2, oy - 2, ox + SW + 1, oy + SH + 1], outline=(70, 90, 110), width=2)

    d.text((ox, oy - 32), "%d. %s" % (idx + 1, name), font=title_font, fill=(200, 220, 240))

os.makedirs(OUT, exist_ok=True)
canvas.save(os.path.join(OUT, "OLED界面预览.png"))
print("已输出:", os.path.join(OUT, "OLED界面预览.png"))
