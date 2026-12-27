# -*- coding: utf-8 -*-
"""Tkinter UI 集成测试：Mock 链路 + 真实 Tk 按键事件；绝不打开真实串口。"""

import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
for path in (ROOT, os.path.join(ROOT, "vendor")):
    if path not in sys.path:
        sys.path.insert(0, path)

import tkinter as tk  # noqa: E402

import keymap  # noqa: E402
import serial_link  # noqa: E402
from serial_shell import SerialShellApp  # noqa: E402
from mock_shell import MockShellLink  # noqa: E402


class UIBase(unittest.TestCase):
    mock_mode = True

    def setUp(self):
        self.root = None
        self.app = None
        self.tmpdir = tempfile.mkdtemp(prefix="serialshell_ui_")
        self.root = tk.Tk()
        self.root.geometry("1180x820+20+20")
        self.app = SerialShellApp(
            self.root, mock_mode=self.mock_mode, no_port_scan=True, log_dir=self.tmpdir)
        if self.mock_mode:
            self.assertTrue(self.wait_until(lambda: self.app.connected and "letter:/$" in self.app.terminal.text()),
                            "mock did not auto-connect")
        else:
            self.pump(0.08)

    def tearDown(self):
        if self.app is not None:
            try:
                self.app._on_close()
            except Exception:
                pass
        if self.root is not None:
            try:
                self.root.destroy()
            except Exception:
                pass
        shutil.rmtree(self.tmpdir, ignore_errors=True)

    def pump(self, seconds=0.06):
        deadline = time.time() + seconds
        while True:
            self.app._pump_events()
            try:
                self.root.update_idletasks()
                self.root.update()
            except tk.TclError:
                break
            if time.time() >= deadline:
                break
            time.sleep(0.005)

    def wait_until(self, predicate, timeout=3.0):
        deadline = time.time() + timeout
        while time.time() < deadline:
            self.app._pump_events()
            try:
                self.root.update_idletasks()
                self.root.update()
            except tk.TclError:
                return False
            if predicate():
                return True
            time.sleep(0.01)
        return predicate()

    def type_text(self, text):
        for ch in text:
            self.app._handle_action(keymap.map_key(ch, ch))
        self.pump()

    def press(self, keysym, char="", state=0):
        self.app._handle_action(keymap.map_key(keysym, char, state))
        self.pump()

    def tk_key(self, sequence):
        self.root.focus_force()
        self.app._focus_terminal()
        self.root.update()
        self.app.text.event_generate(sequence)
        self.pump(0.08)

    def last_line(self):
        lines = self.app.terminal.plain_lines()
        return lines[-1] if lines else ""

    def all_terminal_text(self):
        return self.app.terminal.text()


class RealStartupTests(UIBase):
    mock_mode = False

    def test_real_mode_defaults_and_no_auto_connect(self):
        app = self.app
        self.assertFalse(app.connected)
        self.assertIsNone(app.link)
        self.assertEqual(app.port_var.get(), "COM8")
        self.assertEqual(app.baud_var.get(), "115200")
        self.assertFalse(app.dtr_var.get())
        self.assertFalse(app.rts_var.get())
        self.assertEqual(app.connect_btn.cget("text"), "连接")
        self.assertEqual(app.pill_label.cget("text"), "● 未连接")
        for btn in app.quick_buttons:
            self.assertEqual(str(btn.cget("state")), "disabled")
        self.assertEqual(str(app.raw_btn.cget("state")), "disabled")
        self.assertEqual(str(app.paste_btn.cget("state")), "disabled")
        # 真实模式下未连接时绝不产生 SerialLink（更不会打开 COM8）。
        self.assertNotIsInstance(app.link, serial_link.SerialLink)
        self.root.focus_force()
        app._focus_terminal()
        self.root.update()
        self.assertIs(self.root.focus_get(), app.text)

    def test_disconnected_keys_are_not_buffered_or_sent(self):
        app = self.app
        app._handle_action(keymap.map_key("h", "h"))
        app._handle_action(keymap.map_key("Return", "\r"))
        app._handle_action(keymap.map_key("Tab", "\t"))
        self.pump()
        self.assertIsNone(app.link)
        self.assertIn("未连接", app.notice_label.cget("text"))
        self.assertEqual(app.terminal.text(), "")


class MockUITests(UIBase):
    mock_mode = True

    def test_realtime_keys_and_no_local_echo_duplication(self):
        app = self.app
        self.assertIsInstance(app.link, MockShellLink)
        self.root.focus_force()
        app._focus_terminal()
        self.root.update()
        # 每个可打印字符立即发送，不等待 Enter
        for ch in "ek":
            self.tk_key("<KeyPress-%s>" % ch)
        self.assertEqual(app.link.sent, [b"e", b"k"])
        line = self.last_line()
        self.assertTrue(line.endswith("letter:/$ ek"), repr(line))
        # 设备回显只出现一次；没有 Enter 就还没有执行命令
        self.assertEqual(line.count("ek"), 1, repr(line))
        self.assertNotIn("ekf: task=", self.all_terminal_text())
        # Tab 立即发送 0x09，Mock 完成 ek -> ekf
        self.tk_key("<KeyPress-Tab>")
        self.assertEqual(app.link.sent[-1], b"\x09")
        self.assertTrue(self.last_line().endswith("letter:/$ ekf"), repr(self.last_line()))
        self.assertEqual(app.link.shell.buffer, list("ekf"))
        # Backspace -> 0x7F；Delete -> ESC[3~；Left -> ESC[D；Up -> ESC[A；Enter -> CR
        self.tk_key("<KeyPress-BackSpace>")
        self.assertEqual(app.link.sent[-1], b"\x7f")
        self.assertEqual(app.link.shell.buffer, list("ek"))
        self.tk_key("<KeyPress-Delete>")
        self.assertEqual(app.link.sent[-1], b"\x1b[3~")
        self.tk_key("<KeyPress-Left>")
        self.assertEqual(app.link.sent[-1], b"\x1b[D")
        self.tk_key("<KeyPress-Up>")
        self.assertEqual(app.link.sent[-1], b"\x1b[A")
        self.tk_key("<KeyPress-Return>")
        self.assertEqual(app.link.sent[-1], b"\r")
        self.assertNotIn(b"\r\n", app.link.sent)
        # 所有功能键都返回 "break"，Tk 默认的焦点切换/本地编辑没有发生
        self.assertIs(self.root.focus_get(), app.text)

    def test_tab_completion_and_enter_cr_only(self):
        app = self.app
        self.type_text("ek")
        self.press("Tab", "\t")
        self.press("space", " ")
        self.type_text("status")
        self.press("Return", "\r")
        sent = app.link.sent
        self.assertEqual(sent[:2], [b"e", b"k"])
        self.assertEqual(sent[2], b"\t")
        self.assertEqual(sent[-1], b"\r")
        self.assertNotIn(b"\r\n", b"".join(sent))
        text = self.all_terminal_text()
        self.assertIn("ekf: task=", text)
        self.assertIn("[DEMO] mock data", text)
        # 只出现一次提示符追加，没有 CRLF 造成的第二行空提示符
        self.assertEqual(text.count("ekf: task="), 1)

    def test_delete_semantics_and_history(self):
        app = self.app
        self.type_text("hekp")
        self.press("Left", "")
        self.press("Left", "")
        self.press("Delete", "")
        self.assertEqual(app.link.shell.buffer, list("hep"))
        self.type_text("l")
        self.assertEqual(app.link.shell.buffer, list("help"))
        self.press("Right", "")
        self.press("Return", "\r")
        self.assertIn("Command List:", self.all_terminal_text())
        # 历史：heap / help；Up 两次应回到 heap 并执行
        self.type_text("heap")
        self.press("Return", "\r")
        self.type_text("help")
        self.press("Return", "\r")
        self.press("Up", "")
        self.assertEqual(app.link.shell.buffer, list("help"))
        self.press("Up", "")
        self.assertEqual(app.link.shell.buffer, list("heap"))
        self.press("Return", "\r")
        self.assertIn("FreeRTOS heap free=", self.all_terminal_text())
        # Backspace 在行尾删除
        self.type_text("helpx")
        self.press("BackSpace", "")
        self.press("Return", "\r")
        self.assertEqual(app.link.shell.buffer, [])

    def test_ctrl_c_cancel_line_and_ctrl_l_local_clear(self):
        app = self.app
        self.type_text("garbage")
        self.tk_key("<Control-c>")
        self.assertEqual(app.link.sent[-1], keymap.CANCEL_LINE_SEQ)
        self.assertNotIn(b"\x03", b"".join(app.link.sent))
        self.assertEqual(app.link.shell.buffer, [])
        self.type_text("heap")
        self.press("Return", "\r")
        self.assertIn("FreeRTOS heap free=", self.all_terminal_text())
        self.assertNotIn("Command not Found", self.all_terminal_text())
        # Ctrl+L 只清本地显示，不清 MCU 行缓冲
        self.type_text("he")
        self.assertEqual(app.link.shell.buffer, list("he"))
        self.tk_key("<Control-l>")
        self.assertEqual(app.terminal.text(), "")
        self.assertEqual(app.link.shell.buffer, list("he"))
        self.type_text("lp")
        self.press("Return", "\r")
        self.assertIn("Command List:", self.all_terminal_text())
        self.assertNotIn(b"\x0c", b"".join(app.link.sent))

    def test_home_and_end_emulated_with_arrows(self):
        app = self.app
        self.type_text("abc")
        self.press("Left", "")
        self.press("Home", "")
        self.assertEqual(app.link.sent[-1], keymap.HOME_SEQ)
        self.type_text("X")
        self.assertEqual(app.link.shell.buffer, list("Xabc"))
        self.press("End", "")
        self.assertEqual(app.link.sent[-1], keymap.END_SEQ)
        self.type_text("Y")
        self.assertEqual(app.link.shell.buffer, list("XabcY"))

    def test_copy_paste_and_select_all(self):
        app = self.app
        self.type_text("heap")
        self.press("Return", "\r")
        text = app.text.get("1.0", "end")
        idx = app.text.search("FreeRTOS", "1.0", stopindex="end")
        self.assertTrue(idx, "heap output not found")
        app.text.tag_add("sel", idx, "%s+8c" % idx)
        self.tk_key("<Control-c>")
        self.assertEqual(self.root.clipboard_get(), "FreeRTOS")
        # Escape 取消选区且不发送
        before = list(app.link.sent)
        self.tk_key("<Escape>")
        self.assertFalse(app.text.tag_ranges("sel"))
        self.assertEqual(app.link.sent, before)
        # 粘贴：CRLF 规范化为 CR，一次发送并执行
        self.root.clipboard_clear()
        self.root.clipboard_append("heap\r\n")
        self.root.update()
        self.tk_key("<Control-v>")
        self.assertIn(b"heap\r", app.link.sent)
        self.assertNotIn(b"\r\n", b"".join(app.link.sent))
        self.assertGreaterEqual(self.all_terminal_text().count("FreeRTOS heap free="), 2)
        # Ctrl+A 全选（不为发送按键）
        before = list(app.link.sent)
        self.tk_key("<Control-a>")
        self.assertTrue(app.text.tag_ranges("sel"))
        self.assertEqual(app.link.sent, before)

    def test_raw_hex_logging_and_clear(self):
        app = self.app
        self.assertTrue(app._send_raw_hex("68 65 61 70 0D"))
        self.pump()
        self.assertEqual(app.link.sent[-1], b"heap\r")
        self.assertIn("FreeRTOS heap free=", self.all_terminal_text())
        sent_before = len(app.link.sent)
        self.assertFalse(app._send_raw_hex("ZZ"))
        self.assertEqual(len(app.link.sent), sent_before)
        self.assertIn("格式错误", app.notice_label.cget("text"))
        # 日志：带时间戳的 RX/TX
        self.assertTrue(app._start_logging())
        self.assertTrue(app._send_quick("help"))
        self.pump()
        log_path = app._last_log_path
        self.assertTrue(log_path and os.path.exists(log_path))
        app._stop_logging(quiet=True)
        with open(log_path, "r", encoding="utf-8") as f:
            log = f.read()
        self.assertRegex(log, r"(?m)^\[\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] (RX|TX) \".*\"$")
        self.assertIn('] TX "help\\r"', log)
        self.assertIn('] RX "', log)
        self.assertIn("Command List:", log)
        # clear 命令 -> ESC[2J ESC[1H，不显示转义码
        self.assertTrue(app._send_quick("clear"))
        self.pump()
        screen = "\n".join(app.terminal.screen_lines())
        self.assertIn("letter:/$", screen)
        self.assertNotIn("\x1b", screen)
        self.assertNotIn("[2J", screen)

    def test_connect_disconnect_ui_and_focus(self):
        app = self.app
        self.assertEqual(app.connect_btn.cget("text"), "断开演示")
        self.assertIn("演示模式", app.pill_label.cget("text"))
        self.assertEqual(str(app.quick_buttons[0].cget("state")), "normal")
        # 断开
        app._toggle_connect()
        self.pump()
        self.assertFalse(app.connected)
        self.assertIsNone(app.link)
        self.assertEqual(app.connect_btn.cget("text"), "连接演示")
        for btn in app.quick_buttons:
            self.assertEqual(str(btn.cget("state")), "disabled")
        self.assertEqual(str(app.raw_btn.cget("state")), "disabled")
        # 未连接时快捷/原始发送不产生链路
        self.assertFalse(app._send_quick("help"))
        self.assertFalse(app._send_raw_hex("0D"))
        # 断开后保留上次显示内容（含提示符/横幅）
        self.assertIn("letter:/$", app.terminal.text())
        # 断开后按键不缓存、不发送
        app._handle_action(keymap.map_key("h", "h"))
        self.assertIn("未连接", app.notice_label.cget("text"))
        # 重新连接（Mock），提示符重新出现
        app._toggle_connect()
        self.assertTrue(self.wait_until(lambda: app.connected and "letter:/$" in app.terminal.text()))
        self.assertEqual(app.connect_btn.cget("text"), "断开演示")
        app._focus_terminal()
        self.root.update()
        self.assertIs(self.root.focus_get(), app.text)


class SmokeCLITests(unittest.TestCase):
    def test_smoke_cli_exits_zero(self):
        env = os.environ.copy()
        env["PYTHONPATH"] = ROOT + os.pathsep + os.path.join(ROOT, "vendor") + os.pathsep + env.get("PYTHONPATH", "")
        env["PYTHONIOENCODING"] = "utf-8"
        proc = subprocess.run(
            [sys.executable, os.path.join(ROOT, "serial_shell.py"), "--smoke-test"],
            cwd=ROOT, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            timeout=40,
        )
        output = proc.stdout.decode("utf-8", "replace")
        self.assertEqual(proc.returncode, 0, output)
        self.assertIn("SMOKE RESULT: PASS", output)
        self.assertNotIn("SMOKE FAIL", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
