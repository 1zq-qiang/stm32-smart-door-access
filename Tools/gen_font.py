# -*- coding: utf-8 -*-
"""
gen_font.py —— 自动生成 SSD1306 用的 16x16 点阵字库（C 源文件）

用法：  python gen_font.py
输出：  ..\Hardware\oledfont.c   和   ..\Hardware\oledfont.h

取模方式：列行式（SSD1306 页寻址格式）
  每个字符占 16x16 像素 = 32 字节
  前 16 字节 = 上半页(第0~7行)，每字节一列，bit0 是最上面一行
  后 16 字节 = 下半页(第8~15行)，同样每字节一列，bit0 是第8行
"""

import os
from PIL import Image, ImageDraw, ImageFont

W = H = 16
FONT_CANDIDATES = [
    (r"C:\Windows\Fonts\simhei.ttf", 16),
    (r"C:\Windows\Fonts\msyh.ttc", 15),
    (r"C:\Windows\Fonts\simsun.ttc", 16),
]

# ---------------- 需要用到的汉字（按界面文案收集） ----------------
CN_CHARS = ("门禁密码锁输入位确认删除验证成功已开自动落失败错误剩余次系统定请等待秒后重试"
            "修改旧新两不一致保存长按取消指纹录人脸模块信息未接能再板"
            # -- WiFi 状态显示（系统信息页）--
            "状态在线初始化中连云端上报启复知无响应")

# ---------------- 需要的 ASCII（可打印字符 32~126） ----------------
ASCII_CHARS = "".join(chr(c) for c in range(32, 127))


def load_font():
    for path, size in FONT_CANDIDATES:
        if os.path.exists(path):
            try:
                return ImageFont.truetype(path, size), path
            except Exception:
                continue
    raise SystemExit("找不到可用中文字体，请检查 C:\\Windows\\Fonts")


def bitmap(ch, font):
    img = Image.new("L", (W, H), 255)
    d = ImageDraw.Draw(img)
    bbox = d.textbbox((0, 0), ch, font=font)
    bw = bbox[2] - bbox[0]
    bh = bbox[3] - bbox[1]
    x = (W - bw) // 2 - bbox[0]
    y = (H - bh) // 2 - bbox[1]
    d.text((x, y), ch, font=font, fill=0)

    px = img.load()
    data = []
    for page in range(2):
        for col in range(W):
            byte = 0
            for bit in range(8):
                row = page * 8 + bit
                if px[col, row] < 150:
                    byte |= (1 << bit)
            data.append(byte)
    return data


def preview(ch, data):
    print("---- U+%04X ----" % ord(ch))
    for row in range(16):
        line = ""
        for col in range(16):
            page = row // 8
            byte = data[page * 16 + col]
            line += "#" if (byte >> (row % 8)) & 1 else "."
        print(line)


def main():
    font, path = load_font()
    print("使用字体:", path)

    chars = []
    for ch in CN_CHARS:
        chars.append((ord(ch), ch, bitmap(ch, font)))
    for ch in ASCII_CHARS:
        chars.append((ord(ch), ch, bitmap(ch, font)))

    here = os.path.dirname(os.path.abspath(__file__))
    hw = os.path.normpath(os.path.join(here, "..", "Hardware"))
    os.makedirs(hw, exist_ok=True)

    # ---------- oledfont.h ----------
    with open(os.path.join(hw, "oledfont.h"), "w", encoding="utf-8", newline="\n") as f:
        f.write("/**\n")
        f.write(" * oledfont.h —— 16x16 点阵字库（由 Tools/gen_font.py 自动生成，请勿手改）\n")
        f.write(" * 每字符 32 字节：前16字节=上半页，后16字节=下半页，列行式取模\n")
        f.write(" */\n")
        f.write("#ifndef __OLEDFONT_H\n#define __OLEDFONT_H\n\n")
        f.write("#include \"stm32f10x.h\"\n\n")
        f.write("typedef struct\n{\n")
        f.write("\tuint16_t Code;          /* Unicode 码点，ASCII 为 0x0020~0x007E */\n")
        f.write("\tuint8_t  Data[32];      /* 16x16 点阵 */\n")
        f.write("} OLED_FontItem;\n\n")
        f.write("extern const OLED_FontItem OLED_Font16[];\n")
        f.write("extern const uint16_t OLED_Font16_Count;\n\n")
        f.write("#endif\n")

    # ---------- oledfont.c ----------
    total = len(chars)
    with open(os.path.join(hw, "oledfont.c"), "w", encoding="utf-8", newline="\n") as f:
        f.write("/**\n")
        f.write(" * oledfont.c —— 16x16 点阵字库（由 Tools/gen_font.py 自动生成，请勿手改）\n")
        f.write(" * 共 %d 个字符（汉字 %d + ASCII %d）\n" % (total, len(CN_CHARS), len(ASCII_CHARS)))
        f.write(" */\n\n")
        f.write("#include \"oledfont.h\"\n\n")
        f.write("const OLED_FontItem OLED_Font16[] =\n{\n")
        for code, ch, data in chars:
            hexs = ",".join("0x%02X" % b for b in data)
            name = ch if 32 <= ord(ch) < 127 else ch
            f.write("\t{0x%04X, {%s}},  /* %s */\n" % (code, hexs, name))
        f.write("};\n\n")
        f.write("const uint16_t OLED_Font16_Count = %d;\n" % total)

    print("已生成 %d 个字符 -> %s" % (total, hw))

    # 抽查预览
    for ch in "门0123456789*#":
        for code, c, data in chars:
            if c == ch:
                preview(ch, data)
                break


if __name__ == "__main__":
    main()
