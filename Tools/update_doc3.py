# -*- coding: utf-8 -*-
"""update_doc3.py —— 文档补上「语音自检」小节，并更新编译数据"""
import io

DOC = r"C:\Users\zq285\Music\新建文件夹 (2)\2-2 STM32密码门锁\使用说明.md"
s = io.open(DOC, encoding="utf-8-sig").read()
n = []


def rep(old, new, tag=""):
    global s
    assert s.count(old) == 1, "锚点[%s] 命中 %d 处" % (tag, s.count(old))
    s = s.replace(old, new)
    n.append(tag)


SECTION = """### 听不到声音？先跑一遍自检

**上电那一刻按住 D 键不放**（先按住 D，再按复位/上电），屏幕会依次显示：

```
TTS SELFTEST
BAUD 9600
LISTEN...
```

播一句「语音测试一二三」，然后再自动切到：

```
TTS SELFTEST
BAUD 115200
LISTEN...
```

再播一遍。两轮之后自动回到正常开机画面，**正常使用不会误触发**（只有上电瞬间按住 D 才进）。

怎么判断：

| 现象 | 结论 | 怎么办 |
|---|---|---|
| 9600 那一遍有声音 | 模块出厂是 9600（绝大多数） | 不用改，正常用 |
| 115200 那一遍有声音 | 模块出厂被改成 115200 | 改 `syn6288.h` 里 `TTS_BAUDRATE` 为 115200，重新编译 |
| 两遍都没声音 | 不是波特率问题 | 查接线：GND 共地、PA9 接模块 **RXD**、VCC 5V、喇叭有没有插在 SPK 上 |
| 有声音但含糊/断续 | 音量太小或供电不够 | 确认 5V 供电，喇叭用 8Ω 0.5W |

---

"""

rep("---\n\n## 七、目录里都是什么", SECTION + "---\n\n## 七、目录里都是什么", "自检小节")

rep("`Program Size: Code=7148 RO-data=6016 RW-data=64 ZI-data=1632`",
    "`Program Size: Code=7404 RO-data=6028 RW-data=64 ZI-data=1632`", "编译数据")

rep("5. **语音数据核验**：在 `Project.axf` 里按 GB2312 字节逐句搜索，9 句播报文案全部命中，没被编译器优化掉。\n"
    "6. **未验证的部分**：",
    "5. **语音数据核验**：在 `Project.axf` 里按 GB2312 字节逐句搜索，播报文案全部命中，没被编译器优化掉。\n"
    "6. **帧格式反验**：用固件的校验算法复算手册 4.4.3~4.4.7 五个命令帧（停止/暂停/恢复/查询/休眠），5 个校验值全部与手册一致。\n"
    "7. **未验证的部分**：", "验证记录")

io.open(DOC, "w", encoding="utf-8-sig", newline="\n").write(s)
print("文档已更新：%s" % " / ".join(n))
