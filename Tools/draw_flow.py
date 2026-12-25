# -*- coding: utf-8 -*-
"""draw_flow.py —— 生成程序流程图（方块 + 直线，不用斜线/折线）"""
import os, math
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, "..", "Documents"))
FONT_PATH = r"C:\Windows\Fonts\simhei.ttf"

W, H = 1900, 1340
BLUE = (47, 111, 179)
LIGHT = (233, 242, 252)
TXT = (28, 38, 52)
AMBER = (253, 246, 232)
AMBER_LINE = (214, 148, 45)
GRAY = (110, 122, 138)
GREEN = (36, 132, 88)
WHITE = (255, 255, 255)

img = Image.new("RGB", (W, H), WHITE)
d = ImageDraw.Draw(img)


def F(sz):
    return ImageFont.truetype(FONT_PATH, sz)


def text(x, y, s, sz, color=TXT, anchor="la"):
    d.text((x, y), s, font=F(sz), fill=color, anchor=anchor)


def box(x1, y1, x2, y2, title, sub=(), fill=LIGHT, outline=BLUE, tsz=24, radius=12, subsz=18):
    d.rounded_rectangle([x1, y1, x2, y2], radius=radius, fill=fill, outline=outline, width=3)
    if sub:
        text((x1 + x2) / 2, y1 + 34, title, tsz, TXT, anchor="mm")
        yy = y1 + 66
        for s in sub:
            text((x1 + x2) / 2, yy, s, subsz, GRAY, anchor="mm")
            yy += subsz + 12
    else:
        text((x1 + x2) / 2, (y1 + y2) / 2, title, tsz, TXT, anchor="mm")


def diamond(cx, cy, hw, hh, title):
    d.polygon([(cx, cy - hh), (cx + hw, cy), (cx, cy + hh), (cx - hw, cy)],
              fill=AMBER, outline=AMBER_LINE, width=3)
    text(cx, cy, title, 24, TXT, anchor="mm")


def arrow(x1, y1, x2, y2, color=BLUE, width=3, head=12):
    d.line([x1, y1, x2, y2], fill=color, width=width)
    ang = math.atan2(y2 - y1, x2 - x1)
    a1 = ang + math.radians(155)
    a2 = ang - math.radians(155)
    d.polygon([(x2, y2),
               (x2 + head * math.cos(a1), y2 + head * math.sin(a1)),
               (x2 + head * math.cos(a2), y2 + head * math.sin(a2))],
              fill=color)


# ---------------- 标题 ----------------
text(W / 2, 32, "密码验证程序流程图（第一版）", 40, BLUE, anchor="mm")
text(W / 2, 74, "实线箭头 = 执行顺序；菱形 = 判断；“→ 回到主界面” = 处理完继续等按键", 21, GRAY, anchor="mm")

# ---------------- 主列 ----------------
box(400, 108, 800, 168, "开始（上电 / 复位）", fill=(226, 236, 226), outline=GREEN, radius=30, tsz=22)
arrow(600, 168, 600, 203)
box(300, 203, 900, 273, "系统初始化：延时·OLED·键盘·蜂鸣器·门锁+舵机归位", tsz=22)
arrow(600, 273, 600, 310)
box(300, 310, 900, 380, "显示主界面：门禁密码锁 / 输入6位密码", tsz=22)
arrow(600, 380, 600, 417)

box(300, 417, 900, 575, "读取键盘 Key_Scan()",
    ["0~9 输入数字      * 退格（删一位）",
     "A 清空输入        # 确认（按一下也行）",
     "输满 6 位 → 自动进入验证，不用按 #"])
arrow(600, 575, 600, 616)

diamond(600, 690, 175, 72, "密码正确？")
text(612, 782, "是", 22, GRAY)
arrow(600, 762, 600, 818)
text(852, 662, "否", 22, GRAY)
arrow(775, 690, 1016, 690)

box(300, 818, 900, 888, "开锁：PB13 置位 + 舵机转到 90°", tsz=22)
arrow(600, 888, 600, 925)
box(300, 925, 900, 1015, "显示「验证成功 / 门锁已开」，倒计时 3 秒", tsz=22)
arrow(600, 1015, 600, 1052)
box(300, 1052, 900, 1132, "3 秒到 → 舵机回 0° 并落锁", tsz=22)
arrow(600, 1132, 600, 1169)
box(370, 1169, 830, 1239, "→ 显示「自动落锁」，回到主界面", fill=(226, 236, 226), outline=GREEN, radius=30, tsz=22)

# ---------------- 右侧：错误分支 ----------------
box(1020, 619, 1700, 761, "验证失败处理",
    ["错误次数 +1（默认静音，不发声）", "清空输入缓冲，密码不留在内存"])
arrow(1360, 761, 1360, 806)

diamond(1360, 880, 175, 72, "错误次数 ≥ 3？")
text(1200, 936, "否", 22, GRAY)
arrow(1190, 892, 1190, 998)
text(1545, 926, "是", 22, GRAY)
arrow(1530, 892, 1530, 998)

box(1020, 998, 1350, 1130, "显示「验证失败」", ["提示「剩余 N 次」", "停留 1.5 秒"], tsz=22)
arrow(1180, 1130, 1180, 1156)
text(1180, 1163, "→ 回到主界面", 20, GREEN, anchor="ma")

box(1370, 998, 1700, 1100, "锁定 30 秒（屏幕倒计时）", tsz=22)
arrow(1535, 1100, 1535, 1137)
box(1370, 1137, 1700, 1207, "锁定结束：错误次数清零", tsz=22)
arrow(1535, 1207, 1535, 1237)
text(1535, 1244, "→ 回到主界面", 20, GREEN, anchor="ma")

# ---------------- 图例 ----------------
text(120, 1292, "说明：锁定期间不响应键盘；验证成功时错误次数同时清零。", 20, GRAY)

os.makedirs(OUT, exist_ok=True)
p = os.path.join(OUT, "程序流程图.png")
img.save(p)
print("已输出:", p)
