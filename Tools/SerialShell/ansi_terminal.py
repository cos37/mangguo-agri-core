# -*- coding: utf-8 -*-
"""SerialShell 的 ANSI/VT 风格终端缓冲区（不依赖 Tk，可独立测试）。

设计目标（与 LetterShell 的实际输出匹配，同时容错常见串口输出）：
  * 设备回显直接渲染，客户端本身绝不回显按键（避免双字）；
  * 处理 CR / LF / BS / TAB / BEL；LF 同时回到行首，兼容只发 LF 的设备；
  * 处理 ESC[2J、ESC[H、ESC[K、光标移动、SGR 颜色（16/256/真彩色）等；
  * 不认识的 CSI / OSC / ESC 序列被安全吞掉，绝不把转义码当乱码显示；
  * 固定屏幕网格（默认 110x32） + 可滚动历史（默认 5000 行，滚出屏幕的行进入历史）；
  * 提供逐行 (文本, 样式区间) 的渲染快照，供 Tk 增量刷新与测试断言。

屏幕语义与真实终端略有简化（串口 Shell 场景足够）：
  * ESC[2J 清屏但保留已滚入历史的旧行；ESC[3J 同时清历史；
  * 本地“清屏”由 UI 调用 clear_all()，会同时清历史；
  * 不做字符宽度 (wcwidth) 计算，CJK 等宽字符按 1 列计（命令/回显基本为 ASCII）；
  * 不做滚动区域 (DECSTBM) 与备用屏幕缓冲；相关序列安全忽略。
"""

import codecs
from collections import namedtuple
from typing import List, Optional, Tuple

# 样式 = (foreground, background, bold)。None 表示终端默认色。
Style = Tuple[Optional[str], Optional[str], bool]
DEFAULT_STYLE = (None, None, False)  # type: Style

RenderRow = namedtuple("RenderRow", "text spans")
# text: 去掉行尾空格的字符串；spans: ((start, end, style), ...)，只含非默认样式区间。


# 16 色前景（暗色终端上易读）；背景使用更深的同色系，避免刺眼。
_FG_COLORS = [
    "#1f2937",  # 30 black
    "#f87171",  # 31 red
    "#4ade80",  # 32 green
    "#fbbf24",  # 33 yellow
    "#60a5fa",  # 34 blue
    "#c084fc",  # 35 magenta
    "#22d3ee",  # 36 cyan
    "#e5e7eb",  # 37 white
    "#6b7280",  # 90 bright black
    "#fca5a5",  # 91 bright red
    "#86efac",  # 92 bright green
    "#fde68a",  # 93 bright yellow
    "#93c5fd",  # 94 bright blue
    "#d8b4fe",  # 95 bright magenta
    "#67e8f9",  # 96 bright cyan
    "#ffffff",  # 97 bright white
]
_BG_COLORS = [
    "#1f2937",  # 40 black
    "#7f1d1d",  # 41 red
    "#14532d",  # 42 green
    "#78350f",  # 43 yellow
    "#1e3a8a",  # 44 blue
    "#581c87",  # 45 magenta
    "#164e63",  # 46 cyan
    "#374151",  # 47 white
    "#4b5563",  # 100 bright black
    "#991b1b",  # 101 bright red
    "#166534",  # 102 bright green
    "#92400e",  # 103 bright yellow
    "#1e40af",  # 104 bright blue
    "#6b21a8",  # 105 bright magenta
    "#155e75",  # 106 bright cyan
    "#6b7280",  # 107 bright white
]


def _palette_256(index: int) -> str:
    """xterm 256 色表 -> #rrggbb。"""
    index = max(0, min(255, int(index)))
    if index < 16:
        return _FG_COLORS[index]
    if index < 232:
        value = index - 16
        r = value // 36
        g = (value % 36) // 6
        b = value % 6
        levels = (0, 95, 135, 175, 215, 255)
        return "#%02x%02x%02x" % (levels[r], levels[g], levels[b])
    gray = 8 + (index - 232) * 10
    return "#%02x%02x%02x" % (gray, gray, gray)


class Terminal(object):
    """可测试的 ANSI 终端缓冲区。"""

    def __init__(self, cols: int = 110, rows: int = 32, max_scrollback: int = 5000):
        self.cols = max(20, int(cols))
        self.rows = max(4, int(rows))
        self.max_scrollback = max(0, int(max_scrollback))
        self.reset()

    # ------------------------------------------------------------------ state
    def reset(self):
        """完整复位终端（等价于收到 RIS / 新会话）。"""
        self._decoder = codecs.getincrementaldecoder("utf-8")("replace")
        self._grid = [[" "] * self.cols for _ in range(self.rows)]
        self._styles = [[DEFAULT_STYLE] * self.cols for _ in range(self.rows)]
        self._scrollback = []  # type: List[RenderRow]
        self._row = 0
        self._col = 0
        self._wrap_pending = False
        self._style = DEFAULT_STYLE  # type: Style
        self._saved = (0, 0, DEFAULT_STYLE)
        self._state = "ground"
        self._csi_buf = ""
        self._osc_buf = ""
        self._charset_pending = False

    def local_clear(self):
        """本地清屏：清掉屏幕与滚动历史，不向设备发送任何字节。"""
        self._grid = [[" "] * self.cols for _ in range(self.rows)]
        self._styles = [[DEFAULT_STYLE] * self.cols for _ in range(self.rows)]
        self._scrollback = []
        self._row = 0
        self._col = 0
        self._wrap_pending = False
        self._style = DEFAULT_STYLE
        self._saved = (0, 0, DEFAULT_STYLE)
        # 保留解析器状态：若恰好有半截转义序列在途，后续字节仍能正确收尾。

    # --------------------------------------------------------------- accessors
    @property
    def cursor(self) -> Tuple[int, int]:
        return self._row, self._col

    @property
    def style(self) -> Style:
        return self._style

    @property
    def scrollback_count(self) -> int:
        return len(self._scrollback)

    def render_rows(self) -> List[RenderRow]:
        """返回 历史行 + 当前屏幕有效行 的渲染快照。"""
        rows = list(self._scrollback)  # type: List[RenderRow]
        last = -1
        for r in range(self.rows):
            row = self._grid[r]
            for c in range(self.cols):
                if row[c] != " ":
                    last = r
                    break
        for r in range(last + 1):
            rows.append(self._render_row(r))
        return rows

    def plain_lines(self) -> List[str]:
        return [row.text for row in self.render_rows()]

    def text(self) -> str:
        return "\n".join(self.plain_lines())

    def screen_lines(self) -> List[str]:
        """只返回当前屏幕（不含滚动历史）的非空到最后一行的文本。"""
        text = []
        last = -1
        for r in range(self.rows):
            if any(ch != " " for ch in self._grid[r]):
                last = r
        for r in range(last + 1):
            text.append(self._render_row(r).text)
        return text

    # ------------------------------------------------------------------- feed
    def feed(self, data) -> str:
        """送入设备输出字节；返回本次解码出的文本（便于调试/测试）。"""
        if isinstance(data, str):
            data = data.encode("utf-8")
        text = self._decoder.decode(bytes(data))
        for ch in text:
            self._consume(ch)
        return text

    # --------------------------------------------------------------- rendering
    def _render_row(self, r: int) -> RenderRow:
        chars = self._grid[r]
        styles = self._styles[r]
        end = self.cols
        while end > 0 and chars[end - 1] == " ":
            end -= 1
        if end == 0:
            return RenderRow("", ())
        spans = []
        start = 0
        cur = styles[0]
        for c in range(1, end):
            st = styles[c]
            if st != cur:
                if cur != DEFAULT_STYLE:
                    spans.append((start, c, cur))
                start = c
                cur = st
        if cur != DEFAULT_STYLE:
            spans.append((start, end, cur))
        return RenderRow("".join(chars[:end]), tuple(spans))

    # ---------------------------------------------------------------- controls
    def _consume(self, ch: str):
        state = self._state
        if state == "ground":
            self._ground(ch)
        elif state == "esc":
            self._escape(ch)
        elif state == "csi":
            self._csi_byte(ch)
        elif state == "osc":
            # OSC: 直到 BEL 或 ST (ESC \)
            if ch == "\x07":
                self._state = "ground"
            elif ch == "\x1b":
                self._state = "osc_esc"
            elif len(self._osc_buf) < 4096:
                self._osc_buf += ch
        elif state == "osc_esc":
            if ch == "\\":
                self._state = "ground"
            elif ch == "\x1b":
                self._state = "osc_esc"
            elif ch == "\x07":
                self._state = "ground"
            else:
                # 不是 ST：丢弃并继续吞 OSC 内容
                self._state = "osc"
        elif state == "string":
            # DCS/SOS/PM/APC：吞到 ST；遇 ESC 进入 osc_esc（同样识别 \）
            if ch == "\x1b":
                self._state = "osc_esc"
            elif ch == "\x07":
                self._state = "ground"
        elif state == "charset":
            # ESC ( B 等：吞掉一个字符
            self._state = "ground"
        elif state == "skip_one":
            self._state = "ground"
        else:
            self._state = "ground"

    def _ground(self, ch: str):
        if ch == "\x1b":
            self._state = "esc"
        elif ch == "\r":
            self._col = 0
            self._wrap_pending = False
        elif ch == "\n":
            self._newline()
        elif ch == "\x08":
            self._wrap_pending = False
            if self._col > 0:
                self._col -= 1
        elif ch == "\t":
            self._tab()
        elif ch == "\x07":
            pass  # BEL：忽略（不响铃，避免刷屏时一直响）
        elif ch == "\x00":
            pass
        elif ord(ch) < 0x20 or ord(ch) == 0x7F:
            pass  # 其余 C0 / DEL：安全丢弃
        else:
            self._put(ch)

    def _escape(self, ch: str):
        if ch == "[":
            self._csi_buf = ""
            self._state = "csi"
        elif ch == "]":
            self._osc_buf = ""
            self._state = "osc"
        elif ch in ("P", "X", "^", "_"):
            self._state = "string"
        elif ch in ("(", ")", "*", "+"):
            self._state = "charset"
        elif ch == "7":
            self._saved = (self._row, self._col, self._style)
            self._state = "ground"
        elif ch == "8":
            self._row, self._col, self._style = self._saved
            self._row = max(0, min(self.rows - 1, self._row))
            self._col = max(0, min(self.cols - 1, self._col))
            self._wrap_pending = False
            self._state = "ground"
        elif ch == "D":  # IND：下移一行，列不变
            if self._row >= self.rows - 1:
                self._scroll_up()
            else:
                self._row += 1
            self._wrap_pending = False
            self._state = "ground"
        elif ch == "E":  # NEL：下移一行并回到行首
            self._newline()
            self._state = "ground"
        elif ch == "M":  # RI：上移一行（顶部则反向滚动）
            if self._row <= 0:
                self._grid.pop()
                self._styles.pop()
                self._grid.insert(0, [" "] * self.cols)
                self._styles.insert(0, [DEFAULT_STYLE] * self.cols)
            else:
                self._row -= 1
            self._wrap_pending = False
            self._state = "ground"
        elif ch == "c":  # RIS：复位终端（保留滚动历史）
            self._grid = [[" "] * self.cols for _ in range(self.rows)]
            self._styles = [[DEFAULT_STYLE] * self.cols for _ in range(self.rows)]
            self._row = 0
            self._col = 0
            self._style = DEFAULT_STYLE
            self._saved = (0, 0, DEFAULT_STYLE)
            self._wrap_pending = False
            self._state = "ground"
        elif ch in ("=", ">", "\\"):
            self._state = "ground"
        else:
            # 未知的两字节 ESC 序列：整体安全丢弃
            self._state = "ground"

    def _csi_byte(self, ch: str):
        code = ord(ch)
        if 0x40 <= code <= 0x7E:  # final byte
            raw = self._csi_buf
            self._csi_buf = ""
            self._state = "ground"
            self._dispatch_csi(raw, ch)
        elif 0x20 <= code <= 0x3F:  # parameter / intermediate bytes
            if len(self._csi_buf) < 64:
                self._csi_buf += ch
        elif ch == "\x1b":
            self._csi_buf = ""
            self._state = "esc"
        elif code < 0x20:
            # CSI 内嵌控制字符：忽略，继续等待 final byte
            pass
        else:
            # 非法字节：放弃该序列，避免把后续文本当参数
            self._csi_buf = ""
            self._state = "ground"

    @staticmethod
    def _parse_params(raw: str) -> Tuple[str, List[int]]:
        """返回 (private_prefix, params)。支持空参数（按 0 处理）。"""
        private = ""
        if raw and raw[0] in "?>=!":
            private = raw[0]
            raw = raw[1:]
        # 去掉中间字节（例如 ' ' 或 '!'）之后的尾巴；参数只取数字/分号。
        cut = len(raw)
        for idx, ch in enumerate(raw):
            if ch.isdigit() or ch == ";":
                continue
            cut = idx
            break
        raw = raw[:cut]
        params = []  # type: List[int]
        if raw == "":
            return private, params
        for part in raw.split(";"):
            if part.isdigit():
                params.append(int(part))
            else:
                params.append(0)
        return private, params

    def _dispatch_csi(self, raw: str, final: str):
        private, params = self._parse_params(raw)

        def p(index: int, default: int = 0) -> int:
            if index < len(params):
                value = params[index]
                return value if value != 0 or default == 0 else default
            return default

        if private:
            # 私有模式（?25l/?1049h 等）不改变画面，安全忽略。
            return

        if final in ("H", "f"):
            row = p(0, 1)
            col = p(1, 1)
            self._row = max(0, min(self.rows - 1, row - 1))
            self._col = max(0, min(self.cols - 1, col - 1))
            self._wrap_pending = False
        elif final == "A":
            self._row = max(0, self._row - max(1, p(0, 1)))
            self._wrap_pending = False
        elif final == "B":
            self._row = min(self.rows - 1, self._row + max(1, p(0, 1)))
            self._wrap_pending = False
        elif final == "C":
            self._col = min(self.cols - 1, self._col + max(1, p(0, 1)))
            self._wrap_pending = False
        elif final == "D":
            self._col = max(0, self._col - max(1, p(0, 1)))
            self._wrap_pending = False
        elif final == "E":
            self._row = min(self.rows - 1, self._row + max(1, p(0, 1)))
            self._col = 0
            self._wrap_pending = False
        elif final == "F":
            self._row = max(0, self._row - max(1, p(0, 1)))
            self._col = 0
            self._wrap_pending = False
        elif final == "G":
            self._col = max(0, min(self.cols - 1, max(1, p(0, 1)) - 1))
            self._wrap_pending = False
        elif final == "d":
            self._row = max(0, min(self.rows - 1, max(1, p(0, 1)) - 1))
            self._wrap_pending = False
        elif final == "J":
            self._erase_display(p(0, 0))
        elif final == "K":
            self._erase_line(p(0, 0))
        elif final == "m":
            self._sgr(params if params else [0])
        elif final == "X":
            count = max(1, p(0, 1))
            end = min(self.cols, self._col + count)
            for c in range(self._col, end):
                self._grid[self._row][c] = " "
                self._styles[self._row][c] = DEFAULT_STYLE
        elif final == "s":
            self._saved = (self._row, self._col, self._style)
        elif final == "u":
            self._row, self._col, self._style = self._saved
            self._row = max(0, min(self.rows - 1, self._row))
            self._col = max(0, min(self.cols - 1, self._col))
            self._wrap_pending = False
        # 其余 CSI（n/c/h/l/t/@/P/L/M 等）安全忽略。

    # --------------------------------------------------------------- primitives
    def _erase_display(self, mode: int):
        if mode == 0:
            for c in range(self._col, self.cols):
                self._grid[self._row][c] = " "
                self._styles[self._row][c] = DEFAULT_STYLE
            for r in range(self._row + 1, self.rows):
                self._grid[r] = [" "] * self.cols
                self._styles[r] = [DEFAULT_STYLE] * self.cols
        elif mode == 1:
            for r in range(0, self._row):
                self._grid[r] = [" "] * self.cols
                self._styles[r] = [DEFAULT_STYLE] * self.cols
            for c in range(0, min(self.cols, self._col + 1)):
                self._grid[self._row][c] = " "
                self._styles[self._row][c] = DEFAULT_STYLE
        elif mode in (2, 3):
            for r in range(self.rows):
                self._grid[r] = [" "] * self.cols
                self._styles[r] = [DEFAULT_STYLE] * self.cols
            if mode == 3:
                self._scrollback = []
        self._wrap_pending = False
        # 光标不动（与 xterm 一致）；LetterShell 的 clear 会紧跟 ESC[1H。

    def _erase_line(self, mode: int):
        if mode == 0:
            start, end = self._col, self.cols
        elif mode == 1:
            start, end = 0, min(self.cols, self._col + 1)
        else:
            start, end = 0, self.cols
        for c in range(start, end):
            self._grid[self._row][c] = " "
            self._styles[self._row][c] = DEFAULT_STYLE

    def _sgr(self, params: List[int]):
        fg, bg, bold = self._style
        i = 0
        while i < len(params):
            code = params[i]
            if code == 0:
                fg, bg, bold = None, None, False
            elif code == 1:
                bold = True
            elif code == 22:
                bold = False
            elif 30 <= code <= 37:
                fg = _FG_COLORS[code - 30]
            elif 90 <= code <= 97:
                fg = _FG_COLORS[code - 90 + 8]
            elif code == 39:
                fg = None
            elif 40 <= code <= 47:
                bg = _BG_COLORS[code - 40]
            elif 100 <= code <= 107:
                bg = _BG_COLORS[code - 100 + 8]
            elif code == 49:
                bg = None
            elif code in (38, 48):
                target_fg = code == 38
                if i + 2 < len(params) and params[i + 1] == 5:
                    color = _palette_256(params[i + 2])
                    i += 2
                    if target_fg:
                        fg = color
                    else:
                        bg = color
                elif i + 4 < len(params) and params[i + 1] == 2:
                    r, g, b = params[i + 2], params[i + 3], params[i + 4]
                    color = "#%02x%02x%02x" % (
                        max(0, min(255, r)),
                        max(0, min(255, g)),
                        max(0, min(255, b)),
                    )
                    i += 4
                    if target_fg:
                        fg = color
                    else:
                        bg = color
                # 参数不完整：忽略该 SGR
            # 其他 SGR（2/3/4/5/7/23/24/25/27 等）安全忽略。
            i += 1
        self._style = (fg, bg, bold)

    def _put(self, ch: str):
        if self._wrap_pending:
            self._newline()
        self._grid[self._row][self._col] = ch
        self._styles[self._row][self._col] = self._style
        if self._col == self.cols - 1:
            self._wrap_pending = True
        else:
            self._col += 1

    def _newline(self):
        if self._row >= self.rows - 1:
            self._scroll_up()
        else:
            self._row += 1
        self._col = 0
        self._wrap_pending = False

    def _scroll_up(self):
        if self.max_scrollback > 0:
            self._scrollback.append(self._render_row(0))
            if len(self._scrollback) > self.max_scrollback:
                del self._scrollback[: len(self._scrollback) - self.max_scrollback]
        self._grid.pop(0)
        self._styles.pop(0)
        self._grid.append([" "] * self.cols)
        self._styles.append([DEFAULT_STYLE] * self.cols)

    def _tab(self):
        if self._wrap_pending:
            self._newline()
        target = ((self._col // 8) + 1) * 8
        if target >= self.cols:
            target = self.cols - 1
            self._wrap_pending = True
        self._col = target
