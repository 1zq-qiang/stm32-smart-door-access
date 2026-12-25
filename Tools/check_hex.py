# -*- coding: utf-8 -*-
"""check_hex.py —— 确认界面中文的 UTF-8 字节真的被编译进固件了"""
import os

root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
axf = os.path.join(root, "Objects", "Project.axf")
hexf = os.path.join(root, "Objects", "Project.hex")

data = open(axf, "rb").read()
print("axf 大小:", len(data))
ok = True
for s in ["门禁密码锁", "请输入密码", "#确认 *删除", "验证成功", "门锁已开", "系统锁定", "自动落锁"]:
    found = s.encode("utf-8") in data
    ok = ok and found
    print("%-10s UTF-8字节是否在固件中: %s" % (s, found))

print("hex 存在:", os.path.exists(hexf), "大小:", os.path.getsize(hexf) if os.path.exists(hexf) else 0)
print("结论:", "中文已正确编入固件" if ok else "中文有缺失，需要检查")
