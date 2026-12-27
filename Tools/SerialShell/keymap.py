# -*- coding: utf-8 -*-
"""按键 -> LetterShell 字节 / 本地动作 的纯函数映射（不依赖 Tk）。

核对依据（LetterShell 3.2.4 源码，见 README “按键兼容性核对”）：
  * Tab           0x09                    -> shellTab（补全；空行列出全部命令）
  * BackSpace     0x7F（或 0x08）         -> shellBackspace（删除光标前一个字符）
  * Delete        ESC [ 3 ~               -> shellDelete（删除光标处字符，不是“吞掉”）
  * Enter         CR (0x0D)（LF 也可）    -> shellEnter；CR+LF 会触发两次，故只发 CR
  * Up/Down       ESC [ A / ESC [ B       -> shellUp / shellDown（最近 5 条历史）
  * Left/Right    ESC [ D / ESC [ C       -> shellLeft / shellRight（行内移动）
  * Home/End      无原生绑定；客户端用 90 次左/右方向键模拟（行缓冲上限 84）
  * Ctrl-C        无原生绑定；客户端用 Home + 90 次 Delete 清空当前行（不发送 0x03）
  * Ctrl-L        无原生绑定；客户端仅清本地显示（不发送 0x0C）
  * Ctrl-A/E      原生不支持；Ctrl-A 作为 GUI “全选”，Ctrl-E 未映射
  * Ctrl-U        原生不支持；客户端复用“取消当前行”
  * PageUp/PageDown 本地滚动历史，不发送
  * F1            本地快捷键说明；其余 F 键/Insert 不发送

Tk 在 Windows 上的 state 位：Shift=0x1，Control=0x4，Alt=0x20000（X11 上 Mod1=0x8，
这里两者都按 Alt 处理）。本模块只负责映射，不直接操作串口或 UI。
"""

from typing import NamedTuple, Optional

# 与 OpenLib/letter-shell/src/shell.c 及 BSP/Src/Board_Shell.c 保持一致：
# s_shell_buffer = 512, SHELL_HISTORY_MAX_NUMBER = 5 -> bufferSize = 512 / (5 + 1) = 85，
# shellInsertByte 在 length >= bufferSize - 1 时拒绝，因此单行最多 84 个字符。
MAX_LINE_CHARS = 84
# 90 次方向键：84 次足以走完整行，多出的 6 次在边界上是安全的 no-op。
SAFE_REPEAT = 90

TAB_BYTE = b"\x09"
BACKSPACE_BYTE = b"\x7f"  # 现代终端惯例；LetterShell 同时接受 0x08
DELETE_SEQ = b"\x1b[3~"
UP_SEQ = b"\x1b[A"
DOWN_SEQ = b"\x1b[B"
RIGHT_SEQ = b"\x1b[C"
LEFT_SEQ = b"\x1b[D"
ENTER_BYTE = b"\x0d"  # 仅 CR；CRLF 会触发两次 shellEnter
HOME_SEQ = LEFT_SEQ * SAFE_REPEAT
END_SEQ = RIGHT_SEQ * SAFE_REPEAT
CANCEL_LINE_SEQ = HOME_SEQ + DELETE_SEQ * SAFE_REPEAT

# 动作类型（字符串便于测试和序列化）
SEND = "send"
COPY = "copy"
PASTE = "paste"
SELECT_ALL = "select_all"
CLEAR_LOCAL = "clear_local"
CANCEL_LINE = "cancel_line"
CTRL_C = "ctrl_c"  # UI 决定：有选区则复制，否则取消当前行
SCROLL_UP = "scroll_up"
SCROLL_DOWN = "scroll_down"
ESCAPE = "escape"
SHOW_HELP = "show_help"
IGNORE = "ignore"

# Tk event.state 位
SHIFT_MASK = 0x0001
CONTROL_MASK = 0x0004
ALT_MASK = 0x0008 | 0x20000


class KeyAction(NamedTuple):
    kind: str
    data: bytes = b""
    notice: str = ""


def _send(data: bytes) -> KeyAction:
    return KeyAction(SEND, data)


def _ignore(notice: str = "") -> KeyAction:
    return KeyAction(IGNORE, b"", notice)


def map_key(keysym: str, char: str = "", state: int = 0) -> KeyAction:
    """把 Tk 的 keysym/char/state 映射成发送字节或本地动作。

    keysym: Tk event.keysym，例如 "Tab"、"Delete"、"BackSpace"、"Left"、"Return"、"a"
    char:   Tk event.char；可打印字符为对应字符，功能键多为 ''
    state:  Tk event.state 位掩码
    """
    keysym = keysym or ""
    char = char or ""
    state = int(state or 0)
    ctrl = bool(state & CONTROL_MASK)
    shift = bool(state & SHIFT_MASK)
    alt = bool(state & ALT_MASK)

    # 纯修饰键/输入法组合状态：静默忽略。
    if keysym in (
        "Shift_L", "Shift_R", "Control_L", "Control_R", "Alt_L", "Alt_R",
        "Meta_L", "Meta_R", "Super_L", "Super_R", "Win_L", "Win_R",
        "Caps_Lock", "Num_Lock", "Scroll_Lock", "ISO_Level3_Shift",
        "Multi_key", "Dead_grave", "Dead_acute", "Dead_circumflex",
        "Dead_tilde", "Dead_diaeresis", "Dead_cedilla", "dead_grave",
        "dead_acute", "dead_circumflex", "dead_tilde", "dead_diaeresis",
        "Print", "Pause", "Menu",
    ):
        return _ignore()

    # Alt 组合：LetterShell 没有 Meta/Alt 键绑定，全部吞掉，避免把字母误发给设备。
    if alt:
        return _ignore("Alt 组合键未映射（不发送）")

    # Ctrl 组合：只实现明确的本地功能；其余吞掉，避免 Tk 默认编辑动作污染画面。
    if ctrl:
        key = keysym.lower()
        if key == "c":
            return KeyAction(COPY, b"", "") if shift else KeyAction(CTRL_C, b"", "")
        if key == "v":
            return KeyAction(PASTE, b"", "")
        if key == "a":
            return KeyAction(SELECT_ALL, b"", "")
        if key == "l":
            return KeyAction(CLEAR_LOCAL, b"", "")
        if key == "u":
            return KeyAction(CANCEL_LINE, CANCEL_LINE_SEQ, "")
        if key in ("backspace", "h"):
            return _send(BACKSPACE_BYTE)
        return _ignore("Ctrl+%s 未映射（不发送）" % keysym)

    # 功能键
    if keysym == "Tab":
        if shift:
            return _ignore("Shift+Tab 未映射（不会移动焦点）")
        return _send(TAB_BYTE)
    if keysym == "ISO_Left_Tab":
        return _ignore("Shift+Tab 未映射（不会移动焦点）")
    if keysym == "BackSpace":
        return _send(BACKSPACE_BYTE)
    if keysym == "Delete":
        return _send(DELETE_SEQ)
    if keysym in ("Return", "KP_Enter"):
        return _send(ENTER_BYTE)
    if keysym == "Left":
        return _send(LEFT_SEQ)
    if keysym == "Right":
        return _send(RIGHT_SEQ)
    if keysym == "Up":
        return _send(UP_SEQ)
    if keysym == "Down":
        return _send(DOWN_SEQ)
    if keysym == "Home":
        return _send(HOME_SEQ)
    if keysym == "End":
        return _send(END_SEQ)
    if keysym == "Prior":  # PageUp
        return KeyAction(SCROLL_UP)
    if keysym == "Next":  # PageDown
        return KeyAction(SCROLL_DOWN)
    if keysym == "Escape":
        return KeyAction(ESCAPE)
    if keysym == "Insert":
        return _ignore("LetterShell 不支持 Insert（不发送）")
    if keysym == "F1":
        return KeyAction(SHOW_HELP)
    if len(keysym) >= 2 and keysym[0] == "F" and keysym[1:].isdigit():
        return _ignore("功能键 %s 未映射（不发送）" % keysym)

    # 可打印字符：直接 UTF-8 编码发送（ASCII 即单字节）。
    if keysym == "space":
        return _send(b" ")
    if len(char) == 1 and char.isprintable():
        try:
            return _send(char.encode("utf-8"))
        except UnicodeEncodeError:
            return _ignore("字符无法编码")
    # 某些布局/小键盘只给 keysym；尝试单字符 keysym。
    if len(keysym) == 1 and keysym.isprintable() and not ctrl and not alt:
        return _send(keysym.encode("utf-8"))
    return _ignore()
