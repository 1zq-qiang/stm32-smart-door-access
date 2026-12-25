# -*- coding: utf-8 -*-
"""draw_wiring.py —— 生成接线图（白底、直线连接、无多余折线）"""
import os
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, "..", "Documents"))
FONT_PATH = r"C:\Windows\Fonts\simhei.ttf"

W, H = 1900, 1460
BLUE = (47, 111, 179)
LIGHT = (233, 242, 252)
TXT = (28, 38, 52)
RED = (196, 58, 48)
GREEN = (36, 132, 88)
GRAY = (110, 122, 138)
WHITE = (255, 255, 255)
AMBER = (247, 247, 240)

img = Image.new("RGB", (W, H), WHITE)
d = ImageDraw.Draw(img)


def F(sz):
    return ImageFont.truetype(FONT_PATH, sz)


def text(x, y, s, sz, color=TXT, anchor="la"):
    d.text((x, y), s, font=F(sz), fill=color, anchor=anchor)


def box(x1, y1, x2, y2, title, fill=LIGHT, outline=BLUE, tsz=26, radius=14):
    d.rounded_rectangle([x1, y1, x2, y2], radius=radius, fill=fill, outline=outline, width=3)
    text((x1 + x2) / 2, y1 + 22, title, tsz, TXT, anchor="mm")


def wire(x1, y1, x2, y2, color=BLUE, width=3):
    d.line([x1, y1, x2, y2], fill=color, width=width)
    r = 4
    d.ellipse([x1 - r, y1 - r, x1 + r, y1 + r], fill=color)
    d.ellipse([x2 - r, y2 - r, x2 + r, y2 + r], fill=color)


# ---------------- 标题 ----------------
text(W / 2, 34, "STM32F103C8T6  电子门禁密码锁 · 接线图", 40, BLUE, anchor="mm")
text(W / 2, 78, "OLED：PB6=SCL，PB7=SDA｜键盘：PA0~PA7｜蜂鸣器：PB12｜舵机：PB8｜门锁：PB13", 22, GRAY, anchor="mm")

# ---------------- 电源轨 ----------------
d.line([300, 150, 1600, 150], fill=RED, width=4)
text(300, 128, "3.3V 电源轨（OLED / 蜂鸣器 / 板子用）", 22, RED, anchor="lm")
d.line([300, 1240, 1600, 1240], fill=GREEN, width=4)
text(300, 1262, "GND 公共地（所有模块的 GND 都要连到这里，包括舵机的电源地）", 22, GREEN, anchor="lm")

# ---------------- 主控 ----------------
MCU = (620, 250, 980, 1175)
box(*MCU, "", fill=(224, 236, 250), outline=BLUE)
text(800, 282, "STM32F103C8T6", 30, TXT, anchor="mm")
text(800, 316, "最小系统板 · 72MHz", 18, GRAY, anchor="mm")
d.line([640, 336, 960, 336], fill=BLUE, width=2)

# 3V3 / GND 引脚
wire(700, 250, 700, 150, RED)
text(712, 214, "3V3", 18, RED)
wire(900, 1175, 900, 1240, GREEN)
text(910, 1185, "GND", 18, GREEN)

# 左侧 PA0~PA7
pa_y = [380, 430, 480, 530, 580, 630, 680, 730]
for i, y in enumerate(pa_y):
    wire(620, y, 560, y)
    text(636, y, "PA%d" % i, 20, TXT, anchor="lm")

# 右侧 PBx
right_pins = [(400, "PB6 / SCL"), (450, "PB7 / SDA"), (690, "PB8"), (940, "PB12"), (1125, "PB13")]
for y, name in right_pins:
    text(964, y, name, 20, TXT, anchor="rm")

# ---------------- 键盘 ----------------
KB = (120, 300, 560, 820)
box(*KB, "4×4 矩阵键盘")
kb_pins = [("R1", 380), ("R2", 430), ("R3", 480), ("R4", 530),
           ("C1", 580), ("C2", 630), ("C3", 680), ("C4", 730)]
for name, y in kb_pins:
    d.ellipse([556, y - 5, 566, y + 5], fill=BLUE)
    text(546, y, name, 18, BLUE, anchor="rm")
gx, gy, cell = 175, 400, 75
col_names = ["C1", "C2", "C3", "C4"]
row_names = ["R1", "R2", "R3", "R4"]
for i in range(4):
    text(gx + i * cell + cell / 2, 378, col_names[i], 18, GRAY, anchor="mm")
for j in range(4):
    text(gx - 18, gy + j * cell + cell / 2, row_names[j], 18, GRAY, anchor="mm")
keys = [["1", "2", "3", "A"], ["4", "5", "6", "B"], ["7", "8", "9", "C"], ["*", "0", "#", "D"]]
for j in range(4):
    for i in range(4):
        x1 = gx + i * cell
        y1 = gy + j * cell
        d.rounded_rectangle([x1 + 3, y1 + 3, x1 + cell - 3, y1 + cell - 3],
                            radius=8, fill=WHITE, outline=(150, 170, 190), width=2)
        text(x1 + cell / 2, y1 + cell / 2, keys[j][i], 26, TXT, anchor="mm")
text(340, 780, "行 = 输出（扫描时拉低）；列 = 输入上拉", 17, GRAY, anchor="mm")

# ---------------- OLED ----------------
box(1080, 330, 1500, 575, "OLED 0.96寸 128×64（I2C）", tsz=24)
text(1100, 400, "SCL ─ 接 PB6", 20, TXT, anchor="lm")
d.ellipse([1076, 395, 1086, 405], fill=BLUE)
text(1100, 450, "SDA ─ 接 PB7", 20, TXT, anchor="lm")
d.ellipse([1076, 445, 1086, 455], fill=BLUE)
text(1100, 495, "VCC ─ 接 3.3V", 20, RED, anchor="lm")
text(1100, 540, "GND ─ 接公共地", 20, GREEN, anchor="lm")
wire(980, 400, 1080, 400)
wire(980, 450, 1080, 450)

# ---------------- 舵机 ----------------
box(1080, 620, 1500, 870, "舵机 SG90 / MG90S（做锁舌）", tsz=24)
text(1100, 690, "信号 ─ 接 PB8（TIM4_CH3）", 20, TXT, anchor="lm")
d.ellipse([1076, 685, 1086, 695], fill=BLUE)
text(1100, 738, "VCC ─ 外部 5V（独立供电）", 20, RED, anchor="lm")
d.ellipse([1076, 733, 1086, 743], fill=RED)
text(1100, 786, "GND ─ 与板子共地", 20, GREEN, anchor="lm")
d.ellipse([1076, 781, 1086, 791], fill=GREEN)
text(1100, 832, "0.5~2.5ms 脉宽 → 0~180°", 18, GRAY, anchor="lm")
wire(980, 690, 1080, 690)

# ---------------- 蜂鸣器 ----------------
box(1080, 895, 1500, 1045, "有源蜂鸣器模块", tsz=24)
text(1100, 940, "I/O ─ 接 PB12（低电平响）", 20, TXT, anchor="lm")
d.ellipse([1076, 935, 1086, 945], fill=BLUE)
text(1100, 985, "VCC ─ 接 3.3V", 20, RED, anchor="lm")
text(1100, 1025, "GND ─ 接公共地", 20, GREEN, anchor="lm")
wire(980, 940, 1080, 940)

# ---------------- 门锁 ----------------
box(1080, 1070, 1500, 1210, "继电器 + 电磁锁（可选）", tsz=24)
text(1100, 1125, "IN ─ 接 PB13（高电平开锁）", 20, TXT, anchor="lm")
d.ellipse([1076, 1120, 1086, 1130], fill=BLUE)
text(1100, 1165, "COM / NO 串接锁的电源回路", 19, GRAY, anchor="lm")
wire(980, 1125, 1080, 1125)

# ---------------- 注意事项 ----------------
text(120, 1310, "注 1：OLED 的 VCC 一定接 3.3V（不要接 5V），GND 必须和单片机共地，否则屏幕不亮。", 20, GRAY)
text(120, 1340, "注 2：舵机不能用板子的 3.3V/5V 供电！SG90 堵转电流约 700mA，会把单片机拉复位；请用独立 5V 电源，两地必须共地。", 20, RED)
text(120, 1370, "注 3：电磁锁电流大，必须用继电器 / MOS 管驱动，单片机 IO 只输出控制信号。舵机和继电器二选一即可。", 20, GRAY)

os.makedirs(OUT, exist_ok=True)
p = os.path.join(OUT, "接线图.png")
img.save(p)
print("已输出:", p)
