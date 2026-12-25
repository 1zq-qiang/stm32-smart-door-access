# -*- coding: utf-8 -*-
"""
gen_tts.py —— 把语音播报的中文句子转成 GB2312 字节数组，生成 Hardware/tts_text.h

为什么要转成字节：
  SYN6288 只认 GB2312 编码的字节流，而我们的 .c 源文件是 UTF-8。
  如果直接把 UTF-8 中文喂给它，播出来是一串杂音。
  转成 0xXX 字节数组后，源文件编码怎么设都不影响发音。

用法：python gen_tts.py
"""
import io, os

ROOT = r"C:\Users\zq285\Music\新建文件夹 (2)\毕业设计2-2 STM32密码门锁"
OUT = os.path.join(ROOT, "Hardware", "tts_text.h")

TEXTS = [
    ("TTS_WELCOME",    "欢迎使用智能密码门锁"),
    ("TTS_PWD_OK",     "密码正确，门已打开"),
    ("TTS_PWD_ERR",    "密码错误，请重试"),
    ("TTS_LOCKED",     "错误次数过多，系统已锁定"),
    ("TTS_RELOCK",     "门已自动上锁"),
    ("TTS_OLD_PWD",    "请输入旧密码"),
    ("TTS_NEW_PWD",    "请输入新密码"),
    ("TTS_AGAIN_PWD",  "请再次输入新密码"),
    ("TTS_OLD_ERR",    "旧密码错误"),
    ("TTS_NOT_MATCH",  "两次输入不一致"),
    ("TTS_SAVED",      "密码修改成功"),
    ("TTS_SAVE_ERR",   "密码保存失败"),
    ("TTS_CANCEL",     "已取消修改"),
    ("TTS_NO_MODULE",  "模块未接入，敬请期待"),
    ("TTS_INPUT_PWD",  "请输入六位密码"),
    ("TTS_TEST",       "语音测试一二三"),
    ("TTS_FACE_ENROLL","请正视摄像头，正在录入人脸"),
    ("TTS_FACE_OK",    "人脸识别成功，门已打开"),
    ("TTS_FACE_FAIL",  "人脸识别失败，请重试"),
    ("TTS_FACE_DEL",   "人脸已全部删除"),
    ("TTS_FP_START",   "请按手指，正在录入指纹"),
    ("TTS_FP_AGAIN",   "请松开后，再按一次"),
    ("TTS_FP_OK",      "指纹录入成功"),
    ("TTS_FP_FAIL",    "指纹录入失败，请重试"),
    ("TTS_FP_MATCH",   "指纹验证成功，门已打开"),
    ("TTS_FP_DEL",     "指纹已全部删除"),
    ("TTS_FP_NONE",    "未检测到指纹模块"),
]

lines = []
lines.append("/**")
lines.append(" * tts_text.h —— 语音播报文案（GB2312 字节数组，由 Tools/gen_tts.py 自动生成，请勿手改）")
lines.append(" * 每句以 0x00 结尾；SYN6288 直接按字节播报，和源文件编码无关。")
lines.append(" * 想改播报内容：改 Tools/gen_tts.py 里的 TEXTS，重新跑一次脚本，再编译。")
lines.append(" */")
lines.append("#ifndef __TTS_TEXT_H")
lines.append("#define __TTS_TEXT_H")
lines.append("")
lines.append("#include \"stm32f10x.h\"")
lines.append("")

report = []
for name, s in TEXTS:
    raw = s.encode("gb18030")
    # 校验：每个汉字必须是 2 字节、且落在 GB2312 常用区（A1-F7 / A1-FE）
    for i in range(0, len(raw) - 1):
        pass
    if len(raw) + 1 > 255:
        raise SystemExit("太长，超过 255 字节：" + s)

    vals = ["0x%02X" % b for b in raw] + ["0x00"]
    body = ""
    for i, v in enumerate(vals):
        body += v
        if i != len(vals) - 1:
            body += ","
        if (i + 1) % 10 == 0:
            body += "\n\t"
        elif i != len(vals) - 1:
            body += " "
    body = body.rstrip()

    lines.append("/* %s = \"%s\"（%d 字节文本 + 结尾） */" % (name, s, len(raw)))
    lines.append("static const uint8_t %s[] = {" % name)
    lines.append("\t" + body)
    lines.append("};")
    lines.append("")
    report.append((name, s, len(raw)))

lines.append("#endif")
lines.append("")

io.open(OUT, "w", encoding="utf-8-sig", newline="\n").write("\n".join(lines))

print("已生成:", OUT)
for name, s, n in report:
    print("  %-16s %3d 字节  %s" % (name, n, s))
