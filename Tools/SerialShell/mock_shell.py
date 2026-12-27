# -*- coding: utf-8 -*-
"""演示/测试用的 Mock LetterShell（不访问任何串口）。

行为按 OpenLib/letter-shell/src/shell.c 的关键路径模拟：
  * 0x09 Tab 补全；0x7F/0x08 Backspace；ESC[3~ Delete；ESC[A/B/C/D 方向键；
  * CR (0x0D) 与 LF (0x0A) 各自都会触发一次 shellEnter（因此 CRLF 会产生双提示符）；
  * 历史记录 5 条；单行上限 84 字符；清屏输出 ESC[2J ESC[1H；
  * 不支持的 Ctrl-C (0x03) / Ctrl-L (0x0C) 会像 LetterShell 一样被当作普通输入字节。
它只用于 --mock 演示与自动化测试；真实 COM8 通讯仍走 SerialLink。
"""

import queue
import sys


COMMAND_NAMES = [
    "help", "heap", "can", "ekf", "imu", "flow", "motor", "log", "cpu",
    "lograte", "bench", "clear", "users", "cmds", "vars", "keys", "sh",
    "sdinfo", "sdmount", "sdtest", "ls", "cd", "lcdtest", "logo",
]

PROMPT = "letter:/$ "
MAX_LINE = 84  # 512 / (5+1) - 1，与 Board_Shell.c 的 s_shell_buffer 一致
HISTORY_MAX = 5


class MockShell(object):
    """极简 LetterShell 模拟器；feed() 接收客户端发来的原始字节。"""

    def __init__(self, emit):
        self.emit = emit
        self.buffer = []
        self.cursor = 0
        self.history = []
        self.hist_index = 0
        self.esc = ""
        self.ekf_running = False
        self.command_count = 0

    # ------------------------------------------------------------------ helpers
    def _prompt(self):
        self.emit(PROMPT)

    def _clear_line_echo(self):
        # 对应 shellClearCommandLine：先把光标右侧字符抹掉，再逐字符 \b \b。
        tail = len(self.buffer) - self.cursor
        if tail > 0:
            self.emit(" " * tail)
        self.emit("\b \b" * len(self.buffer))

    def _replace_line(self, text):
        self._clear_line_echo()
        self.buffer = list(text)
        self.cursor = len(self.buffer)
        self.emit(text)

    def _history_add(self, text):
        if not text:
            return
        if self.history and self.history[-1] == text:
            self.hist_index = len(self.history)
            return
        self.history.append(text)
        if len(self.history) > HISTORY_MAX:
            self.history = self.history[-HISTORY_MAX:]
        self.hist_index = len(self.history)

    def _history_move(self, direction):
        # direction=-1: 更旧（Up）；+1: 更新（Down）
        if direction < 0:
            if self.hist_index > 0:
                self.hist_index -= 1
                self._replace_line(self.history[self.hist_index])
        else:
            if self.hist_index < len(self.history) - 1:
                self.hist_index += 1
                self._replace_line(self.history[self.hist_index])
            elif self.hist_index < len(self.history):
                self.hist_index = len(self.history)
                self._replace_line("")

    def _tab(self):
        prefix = "".join(self.buffer)
        if prefix == "":
            self.emit("\r\nCommand List:\r\n")
            for name in COMMAND_NAMES:
                self.emit("  %s\r\n" % name)
            self._prompt()
            return
        matches = [name for name in COMMAND_NAMES if name.startswith(prefix)]
        if not matches:
            return
        if len(matches) == 1:
            self._replace_line(matches[0])
            return
        # 多个匹配：列出候选，显示公共前缀（与 shellTab 行为一致）
        common = matches[0]
        for name in matches[1:]:
            i = 0
            while i < len(common) and i < len(name) and common[i] == name[i]:
                i += 1
            common = common[:i]
        self.emit("\r\n")
        for name in matches:
            self.emit("  %s\r\n" % name)
        self._prompt()
        self._replace_line(common)

    def _backspace(self):
        if self.cursor == 0:
            return
        if self.cursor == len(self.buffer):
            self.buffer.pop()
            self.cursor -= 1
            self.emit("\b \b")
        else:
            del self.buffer[self.cursor - 1]
            self.cursor -= 1
            self.emit("\b")
            self.emit("".join(self.buffer[self.cursor:]))
            self.emit(" ")
            self.emit("\b" * (len(self.buffer) - self.cursor + 1))

    def _delete(self):
        if self.cursor >= len(self.buffer):
            return
        del self.buffer[self.cursor]
        self.emit("".join(self.buffer[self.cursor:]))
        self.emit(" ")
        self.emit("\b" * (len(self.buffer) - self.cursor + 1))

    def _insert(self, ch):
        if len(self.buffer) >= MAX_LINE:
            self.emit("\r\nWarning: Command is too long\r\n")
            self.emit(PROMPT)
            self.emit("".join(self.buffer))
            return
        self.buffer.insert(self.cursor, ch)
        self.cursor += 1
        self.hist_index = len(self.history)
        if self.cursor == len(self.buffer):
            self.emit(ch)
        else:
            self.emit("".join(self.buffer[self.cursor - 1:]))
            self.emit("\b" * (len(self.buffer) - self.cursor))

    # ----------------------------------------------------------------- commands
    def _run_command(self, line):
        self.command_count += 1
        parts = line.strip().split()
        if not parts:
            return ""
        cmd = parts[0]
        args = parts[1:]
        if cmd == "help":
            lines = ["Command List:"]
            for name in COMMAND_NAMES:
                lines.append("  %-10s %s" % (name, _command_desc(name)))
            lines.append("[DEMO] Mock LetterShell — 没有访问任何串口")
            return "\r\n".join(lines) + "\r\n"
        if cmd == "heap":
            return "FreeRTOS heap free=7784 bytes, tick=12345 (mock)\r\n"
        if cmd == "can":
            return "CAN1 started, ESR=0 TEC=0 REC=0 LEC=0 BOFF=0 (mock)\r\n"
        if cmd == "ekf":
            sub = args[0] if args else "status"
            if sub == "status":
                state = "started" if self.ekf_running else "stopped"
                return (
                    "ekf: task=%s dt=10.000ms\r\n"
                    "pose: x=0.117m y=0.008m yaw=1.250deg\r\n"
                    "vel:  vx=0.100m/s vy=0.000m/s w=0.000rad/s\r\n"
                    "wheel: ok=1 mps=[0.100,0.100,0.100,0.100] curr=[0,0,0,0]mA\r\n"
                    "gyro: yaw=1.250deg w=0.000dps ok=1\r\n"
                    "[DEMO] mock data, no CAN/serial access\r\n" % state
                )
            if sub in ("start", "stop", "reset"):
                self.ekf_running = sub == "start"
                return "ekf: %s%s\r\n" % (sub, "ed" if sub in ("start", "stop") else " requested")
            return "ekf status | reset | start | stop\r\n"
        if cmd == "imu":
            return "imu: ready=1 frames=421 csum_err=0 age=12ms yaw=1.250deg omega=0.000dps (mock)\r\n"
        if cmd == "flow":
            return "flow: ready=0 frames=0 csum_err=0 fmt_err=0 config_try=2 (mock, LC307 未接)\r\n"
        if cmd == "cpu":
            return "task       cpu%\r\nIDLE       98.1%\r\nekf        0.3%\r\nshell      0.1%\r\nCPU busy: 1.9% (mock)\r\n"
        if cmd in ("log", "lograte", "motor", "bench", "sdinfo", "sdmount", "sdtest", "ls", "cd", "lcdtest", "logo"):
            return "%s: mock command (演示模式，不访问硬件)\r\n" % cmd
        if cmd == "clear":
            self.emit("\x1b[2J\x1b[1H")
            return ""
        if cmd == "users":
            return "User List:\r\n  letter (default user)\r\n"
        if cmd in ("cmds", "help"):
            return "Command List:\r\n" + "".join("  %s\r\n" % n for n in COMMAND_NAMES)
        if cmd == "keys":
            return "Key List:\r\n  up/down/left/right/tab/backspace/delete/enter\r\n"
        if cmd == "vars":
            return "Var List:\r\n  (none)\r\n"
        if cmd == "sh":
            return self._run_command(" ".join(args)) if args else "usage: sh <cmd>\r\n"
        return "Command not Found\r\n"

    def _enter(self):
        line = "".join(self.buffer)
        self.buffer = []
        self.cursor = 0
        self.hist_index = len(self.history)
        if line:
            self._history_add(line)
            self.emit("\r\n")
            self.emit(self._run_command(line))
        # 真实 LetterShell 的 shellEnter 总是再写一个 "\r\n" 和提示符。
        self.emit("\r\n")
        self._prompt()

    # -------------------------------------------------------------------- input
    def feed(self, data):
        if isinstance(data, str):
            data = data.encode("utf-8")
        for byte in bytes(data):
            self._feed_byte(byte)

    def _feed_byte(self, byte):
        # 先处理 ESC 序列（与 shellHandler 的 keyValue 匹配等价）
        if self.esc:
            self.esc += chr(byte)
            if self.esc == "\x1b[":
                return
            if self.esc.startswith("\x1b["):
                if len(self.esc) >= 3:
                    # 方向键：ESC[A/B/C/D（第 3 字节即结束）
                    if self.esc in ("\x1b[A", "\x1b[B", "\x1b[C", "\x1b[D"):
                        seq = self.esc
                        self.esc = ""
                        if seq == "\x1b[A":
                            self._history_move(-1)
                        elif seq == "\x1b[B":
                            self._history_move(+1)
                        elif seq == "\x1b[C":
                            if self.cursor < len(self.buffer):
                                self.emit(self.buffer[self.cursor])
                                self.cursor += 1
                        elif seq == "\x1b[D":
                            if self.cursor > 0:
                                self.emit("\b")
                                self.cursor -= 1
                        return
                    # Delete：ESC[3~（第 4 字节 '~' 结束）
                    if self.esc.endswith("~"):
                        seq = self.esc
                        self.esc = ""
                        if seq == "\x1b[3~":
                            self._delete()
                        return
                    if len(self.esc) > 8:
                        self.esc = ""
                return
            # 非 CSI 的 ESC 序列：丢弃
            self.esc = ""
            return

        if byte == 0x1B:
            self.esc = "\x1b"
        elif byte == 0x09:
            self._tab()
        elif byte in (0x08, 0x7F):
            self._backspace()
        elif byte in (0x0D, 0x0A):
            self._enter()
        elif 0x20 <= byte <= 0x7E:
            self._insert(chr(byte))
        elif byte >= 0x80:
            # 极简 UTF-8：收集后按 latin-1 暂存不现实；演示模式只接受 ASCII 命令。
            pass
        elif byte == 0x00:
            pass
        else:
            # 与 LetterShell 一致：未绑定控制字节（如 0x03/0x0C）进入普通输入缓冲。
            self._insert(chr(byte))


def _command_desc(name):
    return {
        "help": "show command info",
        "heap": "show FreeRTOS heap status (mock)",
        "can": "show CAN1 status (mock)",
        "ekf": "EKF status/start/stop (mock)",
        "imu": "HWT101 status (mock)",
        "flow": "LC307 flow status (mock)",
        "cpu": "task CPU usage (mock)",
        "clear": "clear console (ESC[2J ESC[1H)",
    }.get(name, "mock command")


class MockShellLink(object):
    """与 SerialLink 接口一致的演示链路（无串口、无线程、同步处理）。"""

    def __init__(self, emit_banner=True):
        self.events = queue.Queue()
        self.shell = MockShell(self._emit)
        self._is_open = False
        self.port = "MOCK"
        self.baudrate = 115200
        self.dtr = False
        self.rts = False
        self.sent = []  # 每个 send() 的原始字节，供测试断言
        self._emit_banner = emit_banner

    def _emit(self, text):
        if text:
            self.events.put(("rx", text.encode("utf-8")))

    @property
    def is_open(self):
        return self._is_open

    def open(self, port="MOCK", baudrate=115200, dtr=False, rts=False):
        self._is_open = True
        self.port = "MOCK"
        self.baudrate = baudrate
        self.dtr = bool(dtr)
        self.rts = bool(rts)
        self.sent = []
        self.shell = MockShell(self._emit)
        if self._emit_banner:
            self._emit(
                "\x1b[1;36m[DEMO] Mock LetterShell\x1b[0m — 演示模式，未访问任何串口。\r\n"
                "输入 help 查看模拟命令；Tab / ←→ / ↑↓ / Delete / Ctrl+C 均可测试。\r\n"
            )
        self._emit(PROMPT)

    def close(self):
        if self._is_open:
            self._is_open = False
            self.events.put(("closed", ""))

    def send(self, data):
        if not self._is_open:
            raise RuntimeError("演示链路未连接")
        if isinstance(data, str):
            data = data.encode("utf-8")
        data = bytes(data)
        if not data:
            return 0
        self.sent.append(data)
        self.shell.feed(data)
        return len(data)

    def set_dtr(self, value):
        self.dtr = bool(value)

    def set_rts(self, value):
        self.rts = bool(value)

    def poll_event(self):
        try:
            return self.events.get_nowait()
        except queue.Empty:
            return None

    def wait_for_event(self, timeout=1.0):
        try:
            return self.events.get(timeout=timeout)
        except queue.Empty:
            return None


if __name__ == "__main__":
    out = []
    shell = MockShell(out.append)
    shell.feed(b"ek\t status\r")
    sys.stdout.write("".join(out))
