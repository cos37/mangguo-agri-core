# -*- coding: utf-8 -*-
"""按键映射 + ANSI 终端模型单元测试（不打开任何串口）。"""

import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
for path in (ROOT, os.path.join(ROOT, "vendor")):
    if path not in sys.path:
        sys.path.insert(0, path)

import keymap  # noqa: E402
from ansi_terminal import DEFAULT_STYLE, Terminal  # noqa: E402
from serial_shell import parse_hex_bytes, normalize_paste  # noqa: E402


class KeymapTests(unittest.TestCase):
    def send(self, keysym, char="", state=0):
        action = keymap.map_key(keysym, char, state)
        self.assertEqual(action.kind, keymap.SEND, "expected SEND for %r" % keysym)
        return action.data

    def test_printable_immediate(self):
        self.assertEqual(self.send("h", "h"), b"h")
        self.assertEqual(self.send("space", " "), b" ")
        self.assertEqual(self.send("exclam", "!"), b"!")
        self.assertEqual(self.send("1", "1"), b"1")
        self.assertEqual(self.send("Cyrillic_a", "中"), "中".encode("utf-8"))

    def test_enter_is_cr_only(self):
        self.assertEqual(self.send("Return", "\r"), b"\r")
        self.assertEqual(self.send("KP_Enter", "\r"), b"\r")
        self.assertNotIn(b"\n", keymap.ENTER_BYTE)

    def test_tab(self):
        self.assertEqual(self.send("Tab", "\t"), b"\x09")
        self.assertEqual(keymap.map_key("Tab", "\t", keymap.SHIFT_MASK).kind, keymap.IGNORE)

    def test_backspace_accepts_07f(self):
        self.assertEqual(self.send("BackSpace", "\x08"), b"\x7f")
        self.assertEqual(self.send("BackSpace", "\x08", keymap.SHIFT_MASK), b"\x7f")
        self.assertEqual(self.send("h", "\x08", keymap.CONTROL_MASK), b"\x7f")
        self.assertEqual(self.send("BackSpace", "", keymap.CONTROL_MASK), b"\x7f")

    def test_delete_is_esc_3_tilde(self):
        self.assertEqual(self.send("Delete", ""), b"\x1b[3~")
        self.assertEqual(keymap.DELETE_SEQ, b"\x1b[3~")

    def test_arrows(self):
        self.assertEqual(self.send("Up", ""), b"\x1b[A")
        self.assertEqual(self.send("Down", ""), b"\x1b[B")
        self.assertEqual(self.send("Right", ""), b"\x1b[C")
        self.assertEqual(self.send("Left", ""), b"\x1b[D")
        self.assertEqual(self.send("Left", "", keymap.SHIFT_MASK), b"\x1b[D")

    def test_home_end_are_repeated_arrows(self):
        self.assertEqual(self.send("Home", ""), keymap.LEFT_SEQ * keymap.SAFE_REPEAT)
        self.assertEqual(self.send("End", ""), keymap.RIGHT_SEQ * keymap.SAFE_REPEAT)
        self.assertEqual(len(self.send("Home", "")), 3 * keymap.SAFE_REPEAT)
        self.assertGreaterEqual(keymap.SAFE_REPEAT, keymap.MAX_LINE_CHARS + 1)

    def test_cancel_line_workaround(self):
        action = keymap.map_key("c", "", keymap.CONTROL_MASK)
        self.assertEqual(action.kind, keymap.CTRL_C)
        self.assertEqual(action.data, b"")
        action = keymap.map_key("u", "", keymap.CONTROL_MASK)
        self.assertEqual(action.kind, keymap.CANCEL_LINE)
        self.assertEqual(action.data, keymap.CANCEL_LINE_SEQ)
        self.assertEqual(action.data, keymap.LEFT_SEQ * 90 + keymap.DELETE_SEQ * 90)
        self.assertNotIn(b"\x03", action.data)
        self.assertNotIn(b"\x0c", action.data)
        self.assertNotIn(b"\x04", action.data)

    def test_ctrl_and_alt_local_actions(self):
        self.assertEqual(keymap.map_key("l", "", keymap.CONTROL_MASK).kind, keymap.CLEAR_LOCAL)
        self.assertEqual(keymap.map_key("v", "", keymap.CONTROL_MASK).kind, keymap.PASTE)
        self.assertEqual(keymap.map_key("a", "", keymap.CONTROL_MASK).kind, keymap.SELECT_ALL)
        self.assertEqual(keymap.map_key("c", "", keymap.CONTROL_MASK | keymap.SHIFT_MASK).kind,
                         keymap.COPY)
        self.assertEqual(keymap.map_key("x", "", keymap.CONTROL_MASK).kind, keymap.IGNORE)
        self.assertEqual(keymap.map_key("x", "x", 0x20000).kind, keymap.IGNORE)
        self.assertNotIn(b"\x0c", keymap.map_key("l", "", keymap.CONTROL_MASK).data)
        self.assertNotIn(b"\x03", keymap.map_key("c", "", keymap.CONTROL_MASK).data)

    def test_numlock_mod1_state_does_not_swallow_keys_on_windows(self):
        """Windows Tk 把 NumLock 映射为 Mod1(0x8)：NumLock 开时真实按键 state 都带 0x8。

        实测（Tk 8.6.12，SendInput）：plain a=8、Shift+a=9、Ctrl+a=12；NumLock 关时为
        0/1/4。修复前 ALT_MASK 含 0x8，导致每个真实按键都被当成 Alt 组合吞掉。
        """
        if not sys.platform.startswith("win"):
            self.skipTest("NumLock -> Mod1 mapping is Windows-specific")
        # 0x8 不能出现在 Windows 的 Alt 掩码里
        self.assertEqual(keymap.ALT_MASK, keymap.ALT_MASK_WINDOWS)
        self.assertEqual(keymap.ALT_MASK & keymap.MOD1_MASK, 0)
        # 可打印字符（NumLock 开）
        self.assertEqual(self.send("h", "h", 8), b"h")
        self.assertEqual(self.send("space", " ", 8), b" ")
        self.assertEqual(self.send("A", "A", 8 | keymap.SHIFT_MASK), b"A")
        # 功能键（NumLock 开）
        self.assertEqual(self.send("Tab", "\t", 8), b"\x09")
        self.assertEqual(self.send("BackSpace", "\x08", 8), b"\x7f")
        self.assertEqual(self.send("Delete", "", 8), b"\x1b[3~")
        self.assertEqual(self.send("Left", "", 8), b"\x1b[D")
        self.assertEqual(self.send("Right", "", 8), b"\x1b[C")
        self.assertEqual(self.send("Up", "", 8), b"\x1b[A")
        self.assertEqual(self.send("Down", "", 8), b"\x1b[B")
        self.assertEqual(self.send("Home", "", 8), keymap.HOME_SEQ)
        self.assertEqual(self.send("End", "", 8), keymap.END_SEQ)
        self.assertEqual(self.send("Return", "\r", 8), b"\r")
        self.assertEqual(self.send("KP_Enter", "\r", 8), b"\r")
        # Ctrl 组合（NumLock 开）：不能被 0x8 误判成 Alt/IGNORE
        self.assertEqual(keymap.map_key("c", "", 8 | keymap.CONTROL_MASK).kind, keymap.CTRL_C)
        self.assertEqual(keymap.map_key("v", "", 8 | keymap.CONTROL_MASK).kind, keymap.PASTE)
        self.assertEqual(keymap.map_key("a", "", 8 | keymap.CONTROL_MASK).kind, keymap.SELECT_ALL)
        self.assertEqual(keymap.map_key("l", "", 8 | keymap.CONTROL_MASK).kind, keymap.CLEAR_LOCAL)
        self.assertEqual(keymap.map_key("u", "", 8 | keymap.CONTROL_MASK).kind, keymap.CANCEL_LINE)
        self.assertEqual(keymap.map_key(
            "c", "", 8 | keymap.CONTROL_MASK | keymap.SHIFT_MASK).kind, keymap.COPY)
        # 真正的 Alt 位（0x20000）仍吞掉，避免把 Alt 字母误发给设备
        self.assertEqual(keymap.map_key("h", "h", 0x20000).kind, keymap.IGNORE)
        self.assertEqual(keymap.map_key("h", "h", keymap.ALT_MASK).kind, keymap.IGNORE)

    def test_ime_commit_char_beats_odd_keysym(self):
        """中文输入法提交/切换瞬间 Tk 可能给出错误 keysym 但正确 char，应优先按 char 发送。"""
        # 真实事件（IME 从中文切到英文后）：keysym='F1'/char='p'、'8'/'h'、'5'/'e'
        self.assertEqual(self.send("F1", "p"), b"p")
        self.assertEqual(self.send("8", "h"), b"h")
        self.assertEqual(self.send("5", "e"), b"e")
        # 真正的 F1（char 为空）仍打开本地帮助，不发送
        self.assertEqual(keymap.map_key("F1", "").kind, keymap.SHOW_HELP)
        # 输入法组合中的“神秘键”（keysym='??'、char=''）不发送，并提示切英文输入法
        action = keymap.map_key("??", "")
        self.assertEqual(action.kind, keymap.IGNORE)
        self.assertEqual(action.data, b"")
        self.assertIn("输入法", action.notice)
        # 输入法提交后的字符（keysym='??'，char 正确）仍按 UTF-8 发送
        self.assertEqual(self.send("??", "中"), "中".encode("utf-8"))

    def test_page_scroll_and_special(self):
        self.assertEqual(keymap.map_key("Prior", "").kind, keymap.SCROLL_UP)
        self.assertEqual(keymap.map_key("Next", "").kind, keymap.SCROLL_DOWN)
        self.assertEqual(keymap.map_key("F1", "").kind, keymap.SHOW_HELP)
        self.assertEqual(keymap.map_key("F5", "").kind, keymap.IGNORE)
        self.assertEqual(keymap.map_key("Insert", "").kind, keymap.IGNORE)
        self.assertEqual(keymap.map_key("Escape", "").kind, keymap.ESCAPE)
        self.assertEqual(keymap.map_key("Shift_L", "").kind, keymap.IGNORE)

    def test_modifier_keys_do_not_send(self):
        for key in ("Shift_L", "Control_L", "Alt_L", "Caps_Lock", "Num_Lock", "Win_L"):
            self.assertEqual(keymap.map_key(key, "").kind, keymap.IGNORE, key)

    def test_escape_and_insert_are_not_forwarded_blindly(self):
        # LetterShell 无独立 Esc/Insert 绑定；直接发送会插入尾字符，因此客户端吞掉。
        self.assertEqual(keymap.map_key("Escape", "\x1b").kind, keymap.ESCAPE)
        self.assertEqual(keymap.map_key("Insert", "").kind, keymap.IGNORE)
        self.assertEqual(keymap.map_key("Escape", "\x1b").data, b"")


class TerminalTests(unittest.TestCase):
    def test_echo_and_prompt_without_local_duplication(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"letter:/$ help")
        # 只喂了一次设备回显：文本里只能出现一次 help，证明没有本地再回显。
        self.assertEqual(term.plain_lines(), ["letter:/$ help"])
        self.assertEqual(term.text().count("help"), 1)

    def test_crlf_and_lf_and_cr_overwrite(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"one\r\ntwo\nthree\rX")
        self.assertEqual(term.plain_lines(), ["one", "two", "Xhree"])
        self.assertEqual(term.cursor, (2, 1))

    def test_backspace_move_then_overwrite(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"abc\b \b")  # LetterShell 回显退格：\b 空格 \b
        self.assertEqual(term.plain_lines(), ["ab"])
        term.feed(b"XY\bZ")
        self.assertEqual(term.plain_lines(), ["abXZ"])

    def test_tab_expands_to_stop(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"a\tb")
        self.assertEqual(term.plain_lines(), ["a       b"])

    def test_control_bytes_are_dropped_not_displayed(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"\x00\x03\x04\x07\x0c\x7fok")
        self.assertEqual(term.plain_lines(), ["ok"])

    def test_clear_screen_and_home(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"line1\r\nline2\r\n\x1b[2J\x1b[1Hletter:/$ ")
        # 未滚出屏幕的旧行不进入历史；2J 清屏 + H 回左上。
        self.assertEqual(term.plain_lines(), ["letter:/$"])
        self.assertEqual(term.cursor, (0, 10))
        self.assertNotIn("\x1b", term.text())
        self.assertNotIn("[2J", term.text())

    def test_erase_to_end_of_line(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"abcdef\r\x1b[3C\x1b[K")
        self.assertEqual(term.plain_lines(), ["abc"])
        self.assertEqual(term.cursor, (0, 3))
        term.feed(b"X")
        self.assertEqual(term.plain_lines(), ["abcX"])

    def test_erase_line_modes(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"hello\r\x1b[2C\x1b[1K")
        self.assertEqual(term.plain_lines(), ["   lo"])
        term.feed(b"\r\x1b[2K")
        self.assertEqual(term.plain_lines(), [])
        # 2K 后光标位置不变
        self.assertEqual(term.cursor, (0, 0))

    def test_cursor_position_and_movement(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"\x1b[2;3HXYZ")
        self.assertEqual(term.plain_lines(), ["", "  XYZ"])
        term.feed(b"\x1b[1;1H!\x1b[2;1H?")
        # 第二行原来是 "  XYZ"；在列 0 写 '?' 覆盖第一个空格 -> "? XYZ"。
        self.assertEqual(term.plain_lines(), ["!", "? XYZ"])
        term.feed(b"\x1b[10;99H")
        self.assertEqual(term.cursor, (7, 39))

    def test_colors_and_bold_spans(self):
        term = Terminal(cols=60, rows=8)
        term.feed(b"\x1b[31mred\x1b[0m plain \x1b[1;32mboldgreen\x1b[0m")
        rows = term.render_rows()
        self.assertEqual(len(rows), 1)
        row = rows[0]
        self.assertEqual(row.text, "red plain boldgreen")
        self.assertNotIn("\x1b", row.text)
        self.assertEqual(row.spans[0], (0, 3, ("#f87171", None, False)))
        self.assertEqual(row.spans[1], (10, 19, ("#4ade80", None, True)))
        self.assertEqual(row.spans[2], (19, 20, (None, None, False))) if len(row.spans) > 2 else None

    def test_256_and_truecolor_and_background(self):
        term = Terminal(cols=60, rows=8)
        term.feed(b"\x1b[38;5;196mA\x1b[48;2;1;2;3mB\x1b[0mC")
        row = term.render_rows()[0]
        self.assertEqual(row.text, "ABC")
        self.assertEqual(row.spans[0], (0, 1, ("#ff0000", None, False)))
        self.assertEqual(row.spans[1], (1, 2, ("#ff0000", "#010203", False)))
        self.assertEqual(row.spans[2], (2, 3, (None, None, False))) if len(row.spans) > 2 else None
        term.feed(b"\x1b[2J\x1b[H\x1b[41mX\x1b[0m")
        self.assertEqual(term.render_rows()[0].spans[0], (0, 1, (None, "#7f1d1d", False)))

    def test_unknown_sequences_are_swallowed(self):
        term = Terminal(cols=60, rows=8)
        term.feed(b"\x1b]0;window title\x07ok\x1b[?25l!\x1b[999z?\x1bP1;2qdata\x1b\\Z")
        self.assertEqual(term.plain_lines(), ["ok!?Z"])
        self.assertNotIn("\x1b", term.text())
        self.assertNotIn("title", term.text())

    def test_split_escape_and_utf8_across_chunks(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"abcdef\x1b[")
        term.feed(b"2D\x1b[K")  # 左移 2 格后删到行尾
        self.assertEqual(term.plain_lines(), ["abcd"])
        raw = "中文测试".encode("utf-8")
        term.feed(b"\r\n" + raw[:2])
        term.feed(raw[2:])
        self.assertEqual(term.plain_lines()[-1], "中文测试")

    def test_scrollback_and_clear_screen_preserves_history(self):
        term = Terminal(cols=20, rows=4)
        term.feed(b"L1\r\nL2\r\nL3\r\nL4\r\nL5\r\n")
        # 4 行屏幕：L5 写入时滚出 L1、L2 两行；屏幕保留 L3/L4/L5 + 空行。
        self.assertEqual(term.scrollback_count, 2)
        self.assertEqual(term.plain_lines(), ["L1", "L2", "L3", "L4", "L5"])
        term.feed(b"\x1b[2J\x1b[1Hletter:/$")
        self.assertEqual(term.scrollback_count, 2)
        self.assertEqual(term.plain_lines(), ["L1", "L2", "letter:/$"])
        self.assertEqual(term.screen_lines(), ["letter:/$"])

    def test_erase_scrollback_only_mode_3(self):
        term = Terminal(cols=20, rows=4)
        term.feed(b"L1\r\nL2\r\nL3\r\nL4\r\nL5\r\n\x1b[3J\x1b[Hprompt")
        self.assertEqual(term.scrollback_count, 0)
        self.assertEqual(term.plain_lines(), ["prompt"])

    def test_local_clear_clears_everything(self):
        term = Terminal(cols=20, rows=4)
        term.feed(b"L1\r\nL2\r\nL3\r\nL4\r\nL5\r\n")
        term.local_clear()
        self.assertEqual(term.plain_lines(), [])
        self.assertEqual(term.scrollback_count, 0)
        self.assertEqual(term.cursor, (0, 0))

    def test_wrap_deferred_at_last_column(self):
        term = Terminal(cols=20, rows=4)
        term.feed(b"A" * 20 + b"\r\nB")
        self.assertEqual(term.plain_lines(), ["A" * 20, "B"])
        term2 = Terminal(cols=20, rows=4)
        term2.feed(b"B" * 21)
        self.assertEqual(term2.plain_lines(), ["B" * 20, "B"])

    def test_style_does_not_leak_into_plain_after_reset(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"\x1b[31mred\x1b[0m")
        rows = term.render_rows()
        self.assertEqual(rows[0].text, "red")
        self.assertEqual(rows[0].spans, ((0, 3, ("#f87171", None, False)),))
        self.assertEqual(DEFAULT_STYLE, (None, None, False))

    def test_dsr_and_alt_screen_are_ignored(self):
        term = Terminal(cols=40, rows=8)
        term.feed(b"\x1b[6n\x1b[?1049hhello\x1b[?1049l")
        self.assertEqual(term.plain_lines(), ["hello"])


class HelperTests(unittest.TestCase):
    def test_parse_hex_bytes(self):
        self.assertEqual(parse_hex_bytes("0D"), b"\r")
        self.assertEqual(parse_hex_bytes("1B 5B 32 4A"), b"\x1b[2J")
        self.assertEqual(parse_hex_bytes("1b,5b,33,7e"), b"\x1b[3~")
        self.assertEqual(parse_hex_bytes("0x1B 0x5B 0x48"), b"\x1b[H")
        self.assertEqual(parse_hex_bytes("\\x1B\\x5B\\x48"), b"\x1b[H")
        self.assertEqual(parse_hex_bytes("1B5B324A"), b"\x1b[2J")
        for bad in ("", "  ", "1", "ZZ", "0x", "1B 5"):
            with self.assertRaises(ValueError):
                parse_hex_bytes(bad)

    def test_normalize_paste_cr_only(self):
        self.assertEqual(normalize_paste("help\r\nekf status\nheap\r"), b"help\rekf status\rheap\r")
        self.assertEqual(normalize_paste(""), b"")
        self.assertEqual(normalize_paste("中文"), "中文".encode("utf-8"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
