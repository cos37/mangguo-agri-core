# -*- coding: utf-8 -*-
"""Mangguo SerialShell — 面向 LetterShell 的 Windows 实时串口终端。

用法:
    start_serial_shell.bat                  # 真实串口，默认 COM8 / 115200 8N1（需手动点“连接”）
    start_serial_shell.bat --mock           # 演示模式：内置 Mock LetterShell，不访问串口
    start_serial_shell.bat --smoke-test     # 自动冒烟测试后退出，不访问串口
    start_serial_shell.bat --port COM8 --baud 115200

关键设计：
  * 每个可打印字符/功能键立即发送；客户端不做本地行缓冲、不做本地回显；
  * 屏幕只渲染设备回显，支持 CR/LF/BS/TAB 与 ESC[2J/H/K、SGR 颜色、滚动历史；
  * Tab / Delete / 方向键 / Backspace 用 LetterShell 真正识别的字节（见 README）；
  * 未连接时不缓存按键，避免恢复连接后“补发”一串旧按键。
"""

import argparse
import datetime
import os
import re
import sys
import time
import tkinter as tk
import tkinter.font as tkfont
from tkinter import messagebox, ttk

_HERE = os.path.dirname(os.path.abspath(__file__))
_VENDOR = os.path.join(_HERE, "vendor")
if os.path.isdir(_VENDOR) and _VENDOR not in sys.path:
    sys.path.insert(0, _VENDOR)
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

from ansi_terminal import Terminal  # noqa: E402
from keymap import (  # noqa: E402
    CANCEL_LINE, CANCEL_LINE_SEQ, CLEAR_LOCAL, COPY, CTRL_C, ESCAPE, IGNORE,
    PASTE, SCROLL_DOWN, SCROLL_UP, SELECT_ALL, SEND, SHOW_HELP,
    map_key,
)
from serial_link import (  # noqa: E402
    COMMON_BAUDS, DEFAULT_BAUD, DEFAULT_PORT, FIXED_FORMAT, SerialLink,
    SerialLinkError, describe_port, list_serial_ports, pyserial_available,
    import_error_message,
)
from mock_shell import MockShellLink  # noqa: E402

APP_TITLE = "Mangguo SerialShell · LetterShell 串口终端"
APP_VERSION = "0.1.0"

# 配色（暗色终端主题）
BG = "#0b1015"
PANEL = "#111a22"
PANEL2 = "#17232e"
BORDER = "#263746"
FG = "#dbe6ee"
MUTED = "#7f93a3"
ACCENT = "#34d399"
ACCENT_DARK = "#052e2b"
BLUE = "#38bdf8"
WARN = "#fbbf24"
DANGER = "#f87171"
TERM_BG = "#080d12"
TERM_FG = "#d9e3ea"
SEL_BG = "#1e4b6b"
FONT_UI = ("Microsoft YaHei UI", 10)
FONT_UI_SMALL = ("Microsoft YaHei UI", 9)
FONT_UI_BOLD = ("Microsoft YaHei UI", 10, "bold")
FONT_TITLE = ("Segoe UI Semibold", 17)
FONT_MONO = ("Consolas", 11)
QUICK_COMMANDS = [
    ("help", "help"),
    ("ekf status", "ekf status"),
    ("imu status", "imu status"),
    ("flow status", "flow status"),
    ("can", "can"),
    ("heap", "heap"),
]

def parse_hex_bytes(text):
    """解析十六进制字节串：允许空格、逗号、换行及 0x/\\x 前缀。失败抛 ValueError。"""
    if text is None:
        raise ValueError("请输入十六进制字节")
    s = text.strip()
    if not s:
        raise ValueError("请输入十六进制字节")
    # 允许 0x1B / \x1B 写法（连续 \x1B\x5B\x48 或空格分隔均可）。
    s = re.sub(r"\\x|0x", "", s, flags=re.IGNORECASE)
    s = re.sub(r"[\s,;]+", " ", s).strip()
    if not s:
        raise ValueError("请输入十六进制字节")
    parts = []
    for token in s.split(" "):
        if not token:
            continue
        if not re.match(r"^[0-9A-Fa-f]+$", token):
            raise ValueError("含非十六进制字符：%r" % token)
        if len(token) % 2 == 1:
            # 严格要求偶数位，避免 "1B 5 3" 这类歧义。
            raise ValueError("十六进制位数必须为偶数：%r" % token)
        parts.append(token)
    raw = "".join(parts)
    if not raw:
        raise ValueError("请输入十六进制字节")
    if len(raw) // 2 > 4096:
        raise ValueError("一次最多发送 4096 字节")
    return bytes.fromhex(raw)


def normalize_paste(text):
    """剪贴板文本 -> 串口字节：换行统一为 CR（LetterShell 对 CRLF 会触发两次 Enter）。"""
    if not text:
        return b""
    text = text.replace("\r\n", "\r").replace("\n", "\r")
    return text.encode("utf-8")


def _escape_for_log(data):
    """把原始字节渲染为单行、可读、可回溯的日志文本（控制字符转义）。"""
    text = data.decode("utf-8", "replace")
    out = []
    for ch in text:
        code = ord(ch)
        if ch == "\r":
            out.append("\\r")
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\t":
            out.append("\\t")
        elif code == 0x1B:
            out.append("\\x1b")
        elif code < 0x20 or code == 0x7F:
            out.append("\\x%02x" % code)
        else:
            out.append(ch)
    return "".join(out)


def _timestamp(now=None):
    now = now or datetime.datetime.now()
    return now.strftime("%Y-%m-%d %H:%M:%S.") + "%03d" % (now.microsecond // 1000)


def _shorten(text, limit=42):
    text = str(text)
    return text if len(text) <= limit else text[: limit - 1] + "…"


class SerialShellApp(object):
    """Tkinter 主窗口。tests 可直接实例化并调用 _handle_action / _pump_events。"""

    def __init__(self, root, port=DEFAULT_PORT, baud=DEFAULT_BAUD, mock_mode=False,
                 smoke_test=False, no_port_scan=False, log_dir=None):
        self.root = root
        self.mock_mode = bool(mock_mode or smoke_test)
        self.smoke_test = bool(smoke_test)
        self.no_port_scan = bool(no_port_scan)
        self.log_dir = log_dir or os.path.join(_HERE, "logs")
        self.exit_code = 0

        self.link = None
        self.connected = False
        self._ports = []
        self._shown_rows = []  # type: list
        self._rx_count = 0
        self._tx_count = 0
        self._log_file = None
        self._log_path = None
        self._last_log_path = None
        self._logging = False
        self._notice_job = None
        self._poll_job = None
        self._focus_job = None
        self._closed = False
        self._closing = False
        self._help_win = None
        self._raw_win = None
        self._last_notice_kind = "info"
        self._smoke_started = False

        self.terminal = Terminal(cols=110, rows=32, max_scrollback=5000)
        self._style_tags = set()
        self._bold_font = tkfont.Font(family="Consolas", size=11, weight="bold")

        self.port_var = tk.StringVar(value=(port or DEFAULT_PORT))
        self.baud_var = tk.StringVar(value=str(baud or DEFAULT_BAUD))
        self.dtr_var = tk.BooleanVar(value=False)
        self.rts_var = tk.BooleanVar(value=False)

        self._setup_root()
        self._setup_style()
        self._build_ui()
        self._update_connection_ui()
        self._refresh_ports(initial=True)
        self._schedule_poll()
        self.root.protocol("WM_DELETE_WINDOW", self._on_close)
        # 启动后延迟聚焦（窗口真正映射后再抢一次焦点），避免焦点停在根窗口/标题栏。
        self._schedule_initial_focus()

        if self.mock_mode:
            self.root.after(20, self._connect)
        if self.smoke_test:
            self.root.after(320, self._run_smoke)

    # ----------------------------------------------------------------- window
    def _setup_root(self):
        self.root.title(APP_TITLE)
        self.root.configure(bg=BG)
        self.root.geometry("1180x820")
        self.root.minsize(960, 620)
        try:
            icon = tk.PhotoImage(file=os.path.join(_HERE, "assets", "app_icon.png"))
            self.root.iconphoto(True, icon)
            self._icon = icon
        except Exception:
            pass
        self.root.bind("<F1>", lambda _e: self._show_help())
        # 窗口级兜底：焦点在 root/按钮/标签/滚动条/禁用控件上时也捕获按键，
        # 点击主窗口非输入区域后把焦点带回终端。对话框在独立 Toplevel 中，
        # 不会触发这里的绑定，因此不会干扰“原始字节”输入框。
        self.root.bind("<KeyPress>", self._on_window_key, add="+")
        self.root.bind("<Button-1>", self._on_window_click, add="+")
        self.root.bind("<Map>", self._on_window_map, add="+")
        self.root.bind("<FocusIn>", self._on_window_focus_in, add="+")

    def _setup_style(self):
        style = ttk.Style(self.root)
        try:
            style.theme_use("clam")
        except tk.TclError:
            pass
        style.configure("Accent.TButton", background=ACCENT, foreground=ACCENT_DARK,
                        bordercolor=ACCENT, lightcolor=ACCENT, darkcolor=ACCENT,
                        focuscolor=ACCENT, font=FONT_UI_BOLD, padding=(14, 7))
        style.map("Accent.TButton",
                  background=[("active", "#5eead4"), ("pressed", "#2bbf93"),
                              ("disabled", "#1f3a35")],
                  foreground=[("disabled", "#56716b")])
        style.configure("Dark.TButton", background=PANEL2, foreground=FG,
                        bordercolor=BORDER, lightcolor=PANEL2, darkcolor=PANEL2,
                        focuscolor=PANEL2, font=FONT_UI, padding=(9, 5))
        style.map("Dark.TButton",
                  background=[("active", "#223547"), ("pressed", "#1a2b3a"),
                              ("disabled", "#0f171e")],
                  foreground=[("disabled", "#526170")],
                  bordercolor=[("disabled", "#16212b")])
        style.configure("On.TButton", background="#3b2f16", foreground=WARN,
                        bordercolor="#5c481f", lightcolor="#3b2f16", darkcolor="#3b2f16",
                        focuscolor="#3b2f16", font=FONT_UI, padding=(9, 5))
        style.map("On.TButton", background=[("active", "#4d3d1d")],
                  foreground=[("active", "#fde68a")])
        style.configure("Dark.TCombobox", fieldbackground=PANEL2, background=PANEL2,
                        foreground=FG, arrowcolor=FG, bordercolor=BORDER,
                        lightcolor=PANEL2, darkcolor=PANEL2, selectbackground=PANEL2,
                        selectforeground=FG, padding=(6, 4))
        style.map("Dark.TCombobox",
                  fieldbackground=[("disabled", "#0e151c"), ("readonly", PANEL2)],
                  foreground=[("disabled", "#526170"), ("readonly", FG)],
                  arrowcolor=[("disabled", "#526170")],
                  bordercolor=[("focus", ACCENT)])
        style.configure("Dark.TEntry", fieldbackground=PANEL2, foreground=FG,
                        insertcolor=FG, bordercolor=BORDER, lightcolor=PANEL2,
                        darkcolor=PANEL2, padding=(6, 4))
        style.map("Dark.TEntry", bordercolor=[("focus", ACCENT)])
        style.configure("Dark.TCheckbutton", background=BG, foreground=FG,
                        focuscolor=BG, font=FONT_UI, padding=(2, 2))
        style.map("Dark.TCheckbutton",
                  background=[("active", BG)],
                  foreground=[("disabled", "#526170")],
                  indicatorcolor=[("selected", ACCENT), ("!selected", PANEL2)])
        for orient in ("Vertical", "Horizontal"):
            name = "Dark.%s.TScrollbar" % orient
            style.configure(name, background=PANEL2, troughcolor=TERM_BG,
                            bordercolor=TERM_BG, arrowcolor=MUTED,
                            lightcolor=PANEL2, darkcolor=PANEL2, gripcount=0)
            style.map(name, background=[("active", "#2b4254"), ("pressed", "#38556d")])
        self.root.option_add("*TCombobox*Listbox.background", PANEL2)
        self.root.option_add("*TCombobox*Listbox.foreground", FG)
        self.root.option_add("*TCombobox*Listbox.selectBackground", ACCENT)
        self.root.option_add("*TCombobox*Listbox.selectForeground", ACCENT_DARK)
        self.root.option_add("*TCombobox*Listbox.font", FONT_UI)

    def _label(self, parent, text="", fg=FG, font=FONT_UI, **kw):
        return tk.Label(parent, text=text, fg=fg, bg=parent.cget("bg"), font=font, **kw)

    def _build_ui(self):
        # ---------------- header
        header = tk.Frame(self.root, bg=PANEL)
        header.pack(side="top", fill="x")
        head_inner = tk.Frame(header, bg=PANEL)
        head_inner.pack(fill="x", padx=16, pady=10)
        brand = tk.Frame(head_inner, bg=PANEL)
        brand.pack(side="left")
        tk.Label(brand, text="Mangguo SerialShell", fg=FG, bg=PANEL,
                 font=FONT_TITLE).pack(side="left")
        tk.Label(brand, text="  LetterShell 实时串口终端", fg=MUTED, bg=PANEL,
                 font=FONT_UI).pack(side="left", padx=(4, 0))
        pill = tk.Frame(head_inner, bg=PANEL2, highlightthickness=1,
                        highlightbackground=BORDER)
        pill.pack(side="right")
        self.pill_label = tk.Label(pill, text="● 未连接", fg=MUTED, bg=PANEL2,
                                   font=FONT_UI_BOLD)
        self.pill_label.pack(side="left", padx=(10, 6), pady=4)
        self.pill_detail = tk.Label(pill, text="%s · %s %s" % (DEFAULT_PORT, DEFAULT_BAUD, FIXED_FORMAT),
                                    fg=MUTED, bg=PANEL2, font=FONT_UI_SMALL)
        self.pill_detail.pack(side="left", padx=(0, 10), pady=4)

        # ---------------- toolbar row 1: connection
        tb1 = tk.Frame(self.root, bg=BG)
        tb1.pack(side="top", fill="x", padx=14, pady=(10, 2))
        self._label(tb1, "端口").pack(side="left", padx=(0, 6))
        self.port_combo = ttk.Combobox(tb1, textvariable=self.port_var, width=9,
                                       state="normal", style="Dark.TCombobox",
                                       font=FONT_UI)
        self.port_combo.pack(side="left")
        self.port_combo.bind("<<ComboboxSelected>>", self._on_port_changed)
        self.port_combo.bind("<Return>", lambda _e: self._focus_terminal())
        self.refresh_btn = ttk.Button(tb1, text="刷新", style="Dark.TButton",
                                      command=self._on_refresh_clicked)
        self.refresh_btn.pack(side="left", padx=(5, 0))
        self.port_desc_label = self._label(tb1, "", fg=MUTED, font=FONT_UI_SMALL)
        self.port_desc_label.pack(side="left", padx=(8, 16))

        self._label(tb1, "波特率").pack(side="left", padx=(0, 6))
        self.baud_combo = ttk.Combobox(tb1, textvariable=self.baud_var, width=8,
                                       values=[str(b) for b in COMMON_BAUDS],
                                       state="normal", style="Dark.TCombobox",
                                       font=FONT_UI)
        self.baud_combo.pack(side="left")
        self.baud_combo.bind("<<ComboboxSelected>>", lambda _e: self._focus_terminal())
        self.baud_combo.bind("<Return>", lambda _e: self._focus_terminal())
        self._label(tb1, "8N1", fg=BLUE, font=FONT_UI_BOLD).pack(side="left", padx=(8, 16))

        self.dtr_check = ttk.Checkbutton(tb1, text="DTR", variable=self.dtr_var,
                                         style="Dark.TCheckbutton",
                                         command=self._on_flow_toggle)
        self.dtr_check.pack(side="left", padx=(0, 4))
        self.rts_check = ttk.Checkbutton(tb1, text="RTS", variable=self.rts_var,
                                         style="Dark.TCheckbutton",
                                         command=self._on_flow_toggle)
        self.rts_check.pack(side="left", padx=(0, 8))
        self._label(tb1, "默认关闭以避免复位", fg=MUTED, font=FONT_UI_SMALL).pack(side="left")

        self.connect_btn = ttk.Button(tb1, text="连接", style="Accent.TButton",
                                      command=self._toggle_connect)
        self.connect_btn.pack(side="right")

        # ---------------- toolbar row 2: actions + quick commands
        tb2 = tk.Frame(self.root, bg=BG)
        tb2.pack(side="top", fill="x", padx=14, pady=(6, 2))
        self.clear_btn = ttk.Button(tb2, text="清屏", style="Dark.TButton",
                                    command=self._clear_local)
        self.clear_btn.pack(side="left", padx=(0, 5))
        self.copy_btn = ttk.Button(tb2, text="复制", style="Dark.TButton",
                                   command=self._copy_selection)
        self.copy_btn.pack(side="left", padx=(0, 5))
        self.paste_btn = ttk.Button(tb2, text="粘贴", style="Dark.TButton",
                                    command=self._paste)
        self.paste_btn.pack(side="left", padx=(0, 5))
        self.log_btn = ttk.Button(tb2, text="开始日志", style="Dark.TButton",
                                  command=self._toggle_logging)
        self.log_btn.pack(side="left", padx=(0, 5))
        self.raw_btn = ttk.Button(tb2, text="原始字节…", style="Dark.TButton",
                                  command=self._open_raw_dialog)
        self.raw_btn.pack(side="left", padx=(0, 12))

        tk.Frame(tb2, bg=BORDER, width=1, height=22).pack(side="left", padx=(0, 10))
        self._label(tb2, "快捷命令", fg=MUTED, font=FONT_UI_SMALL).pack(side="left", padx=(0, 6))
        self.quick_buttons = []
        for label, command in QUICK_COMMANDS:
            btn = ttk.Button(tb2, text=label, style="Dark.TButton",
                             command=lambda c=command: self._send_quick(c))
            btn.pack(side="left", padx=(0, 4))
            self.quick_buttons.append(btn)

        # ---------------- hint strip
        hint = tk.Frame(self.root, bg=BG)
        hint.pack(side="top", fill="x", padx=14, pady=(6, 6))
        self.focus_dot = tk.Label(hint, text="●", fg=MUTED, bg=BG, font=FONT_UI_SMALL)
        self.focus_dot.pack(side="left", padx=(0, 4))
        self._label(
            hint,
            "键盘直通 LetterShell（无本地缓冲 / 无本地回显）：Tab 补全 · ↑↓ 历史 · ←→ 行内移动 · "
            "Delete 删光标处 · Ctrl+C 复制/取消当前行 · Ctrl+V 粘贴 · Ctrl+L 清屏 · F1 帮助",
            fg=MUTED, font=FONT_UI_SMALL,
        ).pack(side="left")

        # ---------------- status bar (pack bottom before terminal)
        status = tk.Frame(self.root, bg=PANEL, highlightthickness=1,
                          highlightbackground=BORDER)
        status.pack(side="bottom", fill="x")
        left = tk.Frame(status, bg=PANEL)
        left.pack(side="left", padx=12, pady=5)
        self.conn_status = tk.Label(left, text="未连接", fg=MUTED, bg=PANEL,
                                    font=FONT_UI_SMALL)
        self.conn_status.pack(side="left")
        self.focus_label = tk.Label(left, text="  ·  输入区未聚焦", fg=MUTED, bg=PANEL,
                                    font=FONT_UI_SMALL)
        self.focus_label.pack(side="left")
        self.notice_label = tk.Label(status, text="就绪", fg=MUTED, bg=PANEL,
                                     font=FONT_UI_SMALL, anchor="w")
        self.notice_label.pack(side="left", padx=(18, 8))
        right = tk.Frame(status, bg=PANEL)
        right.pack(side="right", padx=12, pady=5)
        self.log_label = tk.Label(right, text="", fg=MUTED, bg=PANEL, font=FONT_UI_SMALL)
        self.log_label.pack(side="left", padx=(0, 14))
        self.counter_label = tk.Label(right, text="RX 0 B  ·  TX 0 B", fg=MUTED,
                                      bg=PANEL, font=FONT_UI_SMALL)
        self.counter_label.pack(side="left")

        # ---------------- terminal
        self.term_frame = tk.Frame(self.root, bg=BORDER, highlightthickness=1,
                                   highlightbackground=BORDER)
        self.term_frame.pack(side="top", fill="both", expand=True, padx=12, pady=(0, 8))
        # Text 始终 disabled：只显示设备回显/选择文本，绝不让 Tk 在本地插入字符。
        # 键盘捕获靠 Text 自身的 <KeyPress> 绑定 + 窗口级 <KeyPress> 兜底，
        # 不依赖 Text 可编辑；真实按键（NumLock 开/关、焦点在按钮或 root 上）都要能发送。
        self.text = tk.Text(
            self.term_frame, wrap="none", state="disabled", bg=TERM_BG, fg=TERM_FG,
            font=FONT_MONO, insertwidth=0, relief="flat", bd=0, highlightthickness=0,
            padx=12, pady=8, selectbackground=SEL_BG, selectforeground="#ffffff",
            exportselection=False, undo=False, cursor="xterm",
        )
        self.text.grid(row=0, column=0, sticky="nsew")
        self.vbar = ttk.Scrollbar(self.term_frame, orient="vertical",
                                  command=self.text.yview,
                                  style="Dark.Vertical.TScrollbar")
        self.vbar.grid(row=0, column=1, sticky="ns")
        self.hbar = ttk.Scrollbar(self.term_frame, orient="horizontal",
                                  command=self.text.xview,
                                  style="Dark.Horizontal.TScrollbar")
        self.hbar.grid(row=1, column=0, sticky="ew")
        self.term_frame.grid_rowconfigure(0, weight=1)
        self.term_frame.grid_columnconfigure(0, weight=1)
        self.text.configure(yscrollcommand=self.vbar.set, xscrollcommand=self.hbar.set)
        self.text.bind("<KeyPress>", self._on_key)
        self.text.bind("<FocusIn>", self._on_focus_in)
        self.text.bind("<FocusOut>", self._on_focus_out)
        self.text.bind("<Button-3>", self._show_context_menu)
        self.text.bind("<Button-1>", self._on_text_click, add="+")

        self.text.tag_configure("sel", background=SEL_BG, foreground="#ffffff")
        self._context_menu = tk.Menu(
            self.root, tearoff=0, bg=PANEL2, fg=FG, activebackground=ACCENT,
            activeforeground=ACCENT_DARK, font=FONT_UI,
        )
        self._context_menu.add_command(label="复制选中 (Ctrl+C)", command=self._copy_selection)
        self._context_menu.add_command(label="粘贴并发送 (Ctrl+V)", command=self._paste)
        self._context_menu.add_command(label="全选 (Ctrl+A)", command=self._select_all)
        self._context_menu.add_separator()
        self._context_menu.add_command(label="清屏 (Ctrl+L)", command=self._clear_local)
        self._context_menu.add_command(label="发送原始字节…", command=self._open_raw_dialog)
        self._context_menu.add_command(label="开始/停止日志", command=self._toggle_logging)
        self._context_menu.add_command(label="打开日志目录", command=self._open_log_dir)

        self._tune_focus_traversal()
        self._focus_terminal()

    # ------------------------------------------------------------------ ports
    def _refresh_ports(self, initial=False):
        if self.mock_mode or self.no_port_scan:
            self._ports = []
            if self.mock_mode:
                self.port_var.set("MOCK")
            self.port_desc_label.configure(text="")
            return
        self._ports = list_serial_ports()
        self.port_combo["values"] = [p["device"] for p in self._ports]
        current = (self.port_var.get() or "").strip()
        if initial and not current:
            self.port_var.set(DEFAULT_PORT)
        self._update_port_desc()

    def _update_port_desc(self):
        if self.mock_mode:
            self.port_desc_label.configure(text="")
            return
        current = (self.port_var.get() or "").strip()
        desc = describe_port(current, self._ports) if current else ""
        if desc:
            self.port_desc_label.configure(text=_shorten(desc, 36), fg=MUTED)
        elif self._ports:
            self.port_desc_label.configure(text="未检测到该端口", fg=WARN)
        else:
            self.port_desc_label.configure(text="", fg=MUTED)

    def _on_port_changed(self, _event=None):
        self._update_port_desc()
        self._focus_terminal()

    def _on_refresh_clicked(self):
        if self.connected or self.mock_mode:
            return
        self._refresh_ports()
        self._notice("端口列表已刷新（只读枚举，不打开串口）", "info")
        self._focus_terminal()

    def _on_flow_toggle(self):
        value_dtr = bool(self.dtr_var.get())
        value_rts = bool(self.rts_var.get())
        if self.connected and self.link is not None:
            self.link.set_dtr(value_dtr)
            self.link.set_rts(value_rts)
            self._notice("DTR=%s，RTS=%s（已应用到当前连接）" % (
                "开" if value_dtr else "关", "开" if value_rts else "关"), "info")
        self._focus_terminal()

    # ------------------------------------------------------------- connection
    def _toggle_connect(self):
        if self.connected:
            self._disconnect()
        else:
            self._connect()

    def _connect(self):
        if self.connected or self._closing:
            return
        if self.mock_mode:
            link = MockShellLink()
        else:
            if not pyserial_available():
                messagebox.showerror("缺少 pyserial", import_error_message(), parent=self.root)
                return
            port = (self.port_var.get() or "").strip()
            if not port:
                messagebox.showerror("端口为空", "请填写 COM 号（默认 COM8）或点击“刷新”。", parent=self.root)
                self._focus_terminal()
                return
            try:
                baud = int((self.baud_var.get() or "").strip())
            except ValueError:
                messagebox.showerror("波特率无效", "波特率必须是整数，例如 115200。", parent=self.root)
                self._focus_terminal()
                return
            link = SerialLink()

        try:
            link.open(
                port="MOCK" if self.mock_mode else (self.port_var.get() or "").strip(),
                baudrate=115200 if self.mock_mode else int((self.baud_var.get() or "115200").strip()),
                dtr=bool(self.dtr_var.get()),
                rts=bool(self.rts_var.get()),
            )
        except SerialLinkError as exc:
            try:
                link.close()
            except Exception:
                pass
            self._notice("连接失败：%s" % str(exc).splitlines()[0], "error", 0)
            messagebox.showerror("连接失败", str(exc), parent=self.root)
            self._focus_terminal()
            return
        except Exception as exc:
            try:
                link.close()
            except Exception:
                pass
            self._notice("连接失败：%s" % exc, "error", 0)
            messagebox.showerror("连接失败", "打开串口失败：%s" % exc, parent=self.root)
            self._focus_terminal()
            return

        self.link = link
        self.connected = True
        self._rx_count = 0
        self._tx_count = 0
        # 重新连接时清空显示；不手动清 _shown_rows，让 _render_terminal 按差异真正删除旧文本。
        self.terminal.reset()
        self._render_terminal(force_bottom=True)
        self._update_connection_ui()
        self._update_counters()
        if self.mock_mode:
            self._notice("演示模式：Mock LetterShell，未访问任何串口", "info", 4000)
        else:
            self._notice("已连接 %s @ %s %s · DTR=%s RTS=%s" % (
                (self.port_var.get() or "").strip(), self.baud_var.get(), FIXED_FORMAT,
                "开" if self.dtr_var.get() else "关",
                "开" if self.rts_var.get() else "关"), "ok", 4000)
        self._focus_terminal()

    def _disconnect(self, from_error=False):
        self._stop_logging(quiet=True)
        link = self.link
        self.link = None
        self.connected = False
        if link is not None:
            try:
                link.close()
            except Exception:
                pass
        self._update_connection_ui()
        if not from_error:
            self._notice("已断开连接" + ("（显示内容保留）" if self._shown_rows else ""), "info", 3000)
        self._focus_terminal()

    def _handle_link_error(self, message):
        if not self.connected:
            return
        self._stop_logging(quiet=True)
        link = self.link
        self.link = None
        self.connected = False
        if link is not None:
            try:
                link.close()
            except Exception:
                pass
        self._update_connection_ui()
        self._notice("连接中断：%s" % message, "error", 0)
        self._focus_terminal()

    def _update_connection_ui(self):
        connected = self.connected
        if self.mock_mode:
            if connected:
                self.pill_label.configure(text="● 演示模式", fg=WARN)
                self.pill_detail.configure(text="Mock LetterShell · 未访问串口")
                self.conn_status.configure(text="演示模式 · 未访问任何串口", fg=WARN)
                self.connect_btn.configure(text="断开演示")
            else:
                self.pill_label.configure(text="● 演示未连接", fg=MUTED)
                self.pill_detail.configure(text="Mock LetterShell · 未访问串口")
                self.conn_status.configure(text="演示模式已断开", fg=MUTED)
                self.connect_btn.configure(text="连接演示")
            for w in (self.port_combo, self.baud_combo, self.refresh_btn,
                      self.dtr_check, self.rts_check):
                w.configure(state="disabled")
        else:
            if connected:
                port = (self.port_var.get() or "").strip()
                baud = (self.baud_var.get() or "").strip()
                self.pill_label.configure(text="● 已连接", fg=ACCENT)
                self.pill_detail.configure(text="%s · %s %s" % (port, baud, FIXED_FORMAT))
                self.conn_status.configure(text="已连接 %s · %s %s" % (port, baud, FIXED_FORMAT), fg=ACCENT)
                self.connect_btn.configure(text="断开")
            else:
                port = (self.port_var.get() or "").strip() or DEFAULT_PORT
                baud = (self.baud_var.get() or "").strip() or str(DEFAULT_BAUD)
                self.pill_label.configure(text="● 未连接", fg=MUTED)
                self.pill_detail.configure(text="%s · %s %s" % (port, baud, FIXED_FORMAT))
                self.conn_status.configure(text="未连接", fg=MUTED)
                self.connect_btn.configure(text="连接")
            for w in (self.port_combo, self.baud_combo, self.refresh_btn):
                w.configure(state="disabled" if connected else "normal")
            for w in (self.dtr_check, self.rts_check):
                w.configure(state="normal")
            self._update_port_desc()
        # 依赖连接状态的按钮
        send_state = "normal" if connected else "disabled"
        for w in (self.raw_btn, self.paste_btn, self.log_btn):
            w.configure(state=send_state)
        for w in self.quick_buttons:
            w.configure(state=send_state)

    def _schedule_poll(self):
        if not self._closed:
            self._poll_job = self.root.after(15, self._poll_events)

    def _poll_events(self):
        self._poll_job = None
        self._pump_events()
        self._schedule_poll()

    def _pump_events(self, limit=400):
        """处理链路事件队列（测试也可直接调用，无需等待 after）。"""
        if self.link is None:
            return
        for _ in range(limit):
            event = self.link.poll_event()
            if event is None:
                break
            kind = event[0]
            if kind == "rx":
                self._handle_rx(event[1])
            elif kind == "error":
                self._handle_link_error(event[1])
                break
            elif kind == "notice":
                if len(event) > 1 and event[1]:
                    self._notice(event[1], "info", 3500)
            elif kind == "closed":
                if self.connected:
                    self._handle_link_error("串口已关闭")

    def _handle_rx(self, data):
        data = bytes(data)
        if not data:
            return
        self._rx_count += len(data)
        self._log_data("RX", data)
        self.terminal.feed(data)
        self._render_terminal()
        self._update_counters()

    # --------------------------------------------------------------- rendering
    def _style_tag(self, style):
        fg, bg, bold = style
        tag = "st_%s_%s_%s" % (
            (fg or "d").lstrip("#"), (bg or "d").lstrip("#"), "b" if bold else "n")
        if tag not in self._style_tags:
            self._style_tags.add(tag)
            kwargs = {}
            if fg:
                kwargs["foreground"] = fg
            if bg:
                kwargs["background"] = bg
            if bold:
                kwargs["font"] = self._bold_font
            self.text.tag_configure(tag, **kwargs)
        return tag

    def _apply_row_tags(self, line_no, row):
        for start, end, style in row.spans:
            tag = self._style_tag(style)
            self.text.tag_add(tag, "%d.%d" % (line_no, start), "%d.%d" % (line_no, end))

    def _render_terminal(self, force_bottom=False):
        rows = self.terminal.render_rows()
        old = self._shown_rows
        try:
            at_bottom = self.text.yview()[1] >= 0.999
        except Exception:
            at_bottom = True
        first = 0
        limit = min(len(old), len(rows))
        while first < limit and old[first] == rows[first]:
            first += 1
        if first == len(old) and len(rows) == len(old):
            return
        self.text.configure(state="normal")
        try:
            if first == 0:
                self.text.delete("1.0", "end")
                if rows:
                    self.text.insert("1.0", "\n".join(r.text for r in rows))
                    for i, row in enumerate(rows):
                        if row.spans:
                            self._apply_row_tags(i + 1, row)
            else:
                if first < len(rows):
                    self.text.delete("%d.0" % (first + 1), "end")
                    self.text.insert("end-1c",
                                     "\n" + "\n".join(r.text for r in rows[first:]))
                    for i in range(first, len(rows)):
                        row = rows[i]
                        if row.spans:
                            self._apply_row_tags(i + 1, row)
                else:
                    self.text.delete("%d.0" % (first + 1), "end")
        finally:
            self.text.configure(state="disabled")
        self._shown_rows = rows
        if at_bottom or force_bottom:
            self.text.see("end")

    def _update_counters(self):
        self.counter_label.configure(
            text="RX %s B  ·  TX %s B" % (_human_bytes(self._rx_count),
                                          _human_bytes(self._tx_count)))

    # ------------------------------------------------------------------ notice
    def _notice(self, text, kind="info", timeout_ms=4000):
        if self._closed:
            return
        colors = {"info": MUTED, "ok": ACCENT, "warn": WARN, "error": DANGER}
        self.notice_label.configure(text=text, fg=colors.get(kind, MUTED))
        self._last_notice_kind = kind
        if self._notice_job is not None:
            try:
                self.root.after_cancel(self._notice_job)
            except Exception:
                pass
            self._notice_job = None
        if timeout_ms:
            self._notice_job = self.root.after(timeout_ms, self._reset_notice)

    def _reset_notice(self):
        self._notice_job = None
        if not self._closed:
            self.notice_label.configure(text="就绪", fg=MUTED)

    # ------------------------------------------------------------------- focus
    def _focus_terminal(self, force=False):
        """把键盘焦点放回终端显示区（Text 保持 disabled，只接收按键、不插入字符）。"""
        if self._closed:
            return
        try:
            if force:
                self.text.focus_force()
            else:
                self.text.focus_set()
        except Exception:
            pass

    def _schedule_initial_focus(self):
        if self._closed:
            return
        if self._focus_job is not None:
            try:
                self.root.after_cancel(self._focus_job)
            except Exception:
                pass
            self._focus_job = None
        self._focus_job = self.root.after(80, self._initial_focus)

    def _initial_focus(self):
        """窗口映射/首次显示后确保终端拿到焦点（避免焦点停在根窗口或标题栏）。"""
        self._focus_job = None
        if self._closed:
            return
        try:
            if not self.root.winfo_exists():
                return
        except tk.TclError:
            return
        self._focus_terminal(force=True)

    def _on_window_map(self, event=None):
        if event is not None and event.widget is not self.root:
            return None
        if hasattr(self, "text"):
            self._schedule_initial_focus()
        return None

    def _on_window_focus_in(self, event=None):
        """窗口重新激活时：若 Tk 焦点停在根窗口/已丢失，则自动回到终端。"""
        if event is not None and event.widget is not self.root:
            return None
        try:
            self.root.after_idle(self._restore_focus_if_needed)
        except Exception:
            pass
        return None

    def _restore_focus_if_needed(self):
        if self._closed:
            return
        try:
            focus = self.root.focus_get()
        except (KeyError, tk.TclError):
            focus = None
        if focus is None or focus is self.root:
            self._focus_terminal()

    def _on_window_click(self, event):
        """点击主窗口任意非输入区域后把焦点还给终端。

        实测：点击“复制”（无选区）会把焦点留在按钮上；点击禁用控件会把焦点
        丢到 root/None——之后 <KeyPress> 只绑在 Text 上就再也收不到按键。
        端口/波特率下拉框在可编辑状态下是例外（用户可能正在手输 COM 号）。
        """
        widget = getattr(event, "widget", None)
        if widget in (self.port_combo, self.baud_combo):
            try:
                if str(widget.cget("state")) != "disabled":
                    return None
            except Exception:
                pass
        try:
            if widget is not None and widget.winfo_toplevel() is not self.root:
                return None
        except Exception:
            return None
        self._focus_terminal()
        return None

    def _event_is_for_input(self, event):
        """按键是否应交给可编辑控件（端口/波特率/对话框输入框），而不是发给 MCU。"""
        widget = getattr(event, "widget", None)
        if widget in (self.port_combo, self.baud_combo):
            return True
        try:
            if widget is not None and widget.winfo_toplevel() is not self.root:
                return True
        except Exception:
            return True
        return False

    def _on_window_key(self, event):
        """窗口级按键兜底：焦点在 root/按钮/标签/滚动条/禁用控件上时仍捕获并发送。"""
        if event.widget is self.text:
            return None
        if self._event_is_for_input(event):
            return None
        self._on_key(event)
        self._focus_terminal()
        return "break"

    def _tune_focus_traversal(self):
        """主窗口按钮/勾选框/下拉框/滚动条不参与 Tab 焦点遍历，避免 Tab 把焦点带离终端。"""
        stack = list(self.root.winfo_children())
        while stack:
            widget = stack.pop()
            if isinstance(widget, tk.Toplevel):
                continue
            stack.extend(widget.winfo_children())
            if widget is self.text:
                continue
            if widget.winfo_class() in ("TButton", "TCheckbutton", "TCombobox", "TScrollbar"):
                try:
                    widget.configure(takefocus=0)
                except tk.TclError:
                    pass

    def _on_focus_in(self, _event=None):
        self.term_frame.configure(highlightbackground=ACCENT)
        self.focus_dot.configure(fg=ACCENT)
        self.focus_label.configure(text="  ·  输入已聚焦", fg=ACCENT)

    def _on_focus_out(self, _event=None):
        self.term_frame.configure(highlightbackground=BORDER)
        self.focus_dot.configure(fg=MUTED)
        self.focus_label.configure(text="  ·  输入区未聚焦", fg=MUTED)

    def _on_text_click(self, _event=None):
        self._focus_terminal()

    # ------------------------------------------------------------------- input
    def _on_key(self, event):
        action = map_key(event.keysym, getattr(event, "char", ""), getattr(event, "state", 0))
        self._handle_action(action)
        return "break"

    def _handle_action(self, action):
        kind = action.kind
        if kind == SEND:
            self._send_bytes(action.data, source="key")
        elif kind == COPY:
            self._copy_selection()
        elif kind == CTRL_C:
            if not self._copy_selection(quiet=True):
                self._send_bytes(CANCEL_LINE_SEQ, source="key")
                if self.connected:
                    self._notice("已取消当前行（客户端模拟：Home + Delete×90；LetterShell 无原生 Ctrl-C）", "info", 3000)
        elif kind == PASTE:
            self._paste()
        elif kind == SELECT_ALL:
            self._select_all()
        elif kind == CLEAR_LOCAL:
            self._clear_local()
        elif kind == CANCEL_LINE:
            self._send_bytes(CANCEL_LINE_SEQ, source="key")
            if self.connected:
                self._notice("已发送“取消当前行”（Home + Delete×90 客户端模拟）", "info", 3000)
        elif kind == SCROLL_UP:
            self.text.yview_scroll(-1, "pages")
        elif kind == SCROLL_DOWN:
            self.text.yview_scroll(1, "pages")
        elif kind == ESCAPE:
            if self.text.tag_ranges("sel"):
                self.text.tag_remove("sel", "1.0", "end")
            else:
                self._notice("Esc 不发送：LetterShell 没有独立 Esc 绑定", "info", 2000)
        elif kind == SHOW_HELP:
            self._show_help()
        elif kind == IGNORE:
            if action.notice:
                self._notice(action.notice, "info", 2500)
        return "break"

    def _send_bytes(self, data, source="key"):
        if isinstance(data, str):
            data = data.encode("utf-8")
        data = bytes(data)
        if not data:
            return False
        if not self.connected or self.link is None:
            self._notice("未连接：请先点击“连接”；按键不会缓存", "warn", 2500)
            return False
        try:
            sent = self.link.send(data)
        except Exception as exc:
            self._notice("发送失败：%s" % exc, "error", 0)
            return False
        self._tx_count += int(sent or len(data))
        self._log_data("TX", data)
        self._update_counters()
        return True

    def _send_quick(self, command):
        if not self.connected:
            self._notice("未连接：请先连接端口", "warn", 2500)
            return False
        ok = self._send_bytes((command + "\r").encode("utf-8"), source="quick")
        self._focus_terminal()
        return ok

    def _send_raw_hex(self, text):
        try:
            data = parse_hex_bytes(text)
        except ValueError as exc:
            self._notice("原始字节格式错误：%s" % exc, "error", 5000)
            return False
        ok = self._send_bytes(data, source="raw")
        if ok:
            self._notice("已发送 %d 字节原始数据：%s" % (len(data), data.hex(" ").upper()), "ok", 3000)
        return ok

    def _paste(self):
        try:
            text = self.root.clipboard_get()
        except tk.TclError:
            self._notice("剪贴板为空或不可读", "warn", 2500)
            return False
        data = normalize_paste(text)
        if not data:
            return False
        ok = self._send_bytes(data, source="paste")
        if ok:
            self._notice("已粘贴并发送 %d 字节（换行已统一为 CR）" % len(data), "ok", 3000)
        self._focus_terminal()
        return ok

    def _copy_selection(self, quiet=False):
        if not self.text.tag_ranges("sel"):
            if not quiet:
                self._notice("没有选中文本：按住鼠标左键拖动选择", "info", 2500)
            return False
        content = self.text.get("sel.first", "sel.last")
        if not content:
            return False
        try:
            self.root.clipboard_clear()
            self.root.clipboard_append(content)
            self.root.update_idletasks()
        except tk.TclError as exc:
            self._notice("复制失败：%s" % exc, "error", 3000)
            return False
        if not quiet:
            self._notice("已复制 %d 个字符到剪贴板" % len(content), "ok", 2000)
        self._focus_terminal()
        return True

    def _select_all(self):
        self.text.tag_add("sel", "1.0", "end-1c")
        self._focus_terminal()

    def _clear_local(self):
        self.terminal.local_clear()
        self._render_terminal(force_bottom=True)
        self._notice("已清屏（仅本地显示；MCU 的输入行不受影响）", "info", 2500)
        self._focus_terminal()

    # ----------------------------------------------------------------- logging
    def _toggle_logging(self):
        if self._logging:
            self._stop_logging()
            self._focus_terminal()
        else:
            self._start_logging()
            self._focus_terminal()

    def _start_logging(self):
        if self._logging:
            return True
        if not self.connected:
            self._notice("请先连接串口再开始日志", "warn", 2500)
            return False
        try:
            os.makedirs(self.log_dir, exist_ok=True)
            now = datetime.datetime.now()
            base = "serial_%s" % now.strftime("%Y%m%d_%H%M%S")
            path = os.path.join(self.log_dir, base + ".log")
            index = 1
            while os.path.exists(path):
                path = os.path.join(self.log_dir, "%s_%d.log" % (base, index))
                index += 1
            f = open(path, "a", encoding="utf-8", newline="\n")
            f.write("# Mangguo SerialShell log\n")
            f.write("# started: %s\n" % _timestamp(now))
            f.write("# mode: %s\n" % ("MOCK (no serial)" if self.mock_mode else "serial"))
            f.write("# port: %s  format: %s  baud: %s\n" % (
                "MOCK" if self.mock_mode else (self.port_var.get() or "").strip(),
                FIXED_FORMAT, self.baud_var.get()))
            f.write("# format: [YYYY-MM-DD HH:MM:SS.mmm] RX|TX \"escaped bytes\"\n")
            f.flush()
        except Exception as exc:
            self._notice("无法创建日志文件：%s" % exc, "error", 5000)
            return False
        self._log_file = f
        self._log_path = path
        self._last_log_path = path
        self._logging = True
        self.log_btn.configure(text="停止日志", style="On.TButton")
        self.log_label.configure(text="● 记录中: %s" % os.path.basename(path), fg=WARN)
        self._notice("开始记录日志：%s" % path, "ok", 4000)
        return True

    def _stop_logging(self, quiet=False):
        if not self._logging and self._log_file is None:
            self.log_btn.configure(text="开始日志", style="Dark.TButton")
            self.log_label.configure(text="")
            return
        path = self._log_path
        try:
            if self._log_file is not None:
                self._log_file.flush()
                self._log_file.close()
        except Exception:
            pass
        self._log_file = None
        self._logging = False
        self._log_path = None
        self.log_btn.configure(text="开始日志", style="Dark.TButton")
        self.log_label.configure(text="")
        if not quiet:
            self._notice("日志已保存：%s" % (path or "(未写入)"), "ok", 4000)

    def _log_data(self, direction, data):
        if not self._logging or self._log_file is None:
            return
        try:
            self._log_file.write('[%s] %s "%s"\n' % (
                _timestamp(), direction, _escape_for_log(data)))
            self._log_file.flush()
        except Exception as exc:
            self._notice("写日志失败：%s" % exc, "error", 4000)
            try:
                self._log_file.close()
            except Exception:
                pass
            self._log_file = None
            self._logging = False
            self.log_btn.configure(text="开始日志", style="Dark.TButton")
            self.log_label.configure(text="")

    def _open_log_dir(self):
        try:
            os.makedirs(self.log_dir, exist_ok=True)
            if hasattr(os, "startfile"):
                os.startfile(self.log_dir)  # type: ignore[attr-defined]
            else:
                self._notice("日志目录：%s" % self.log_dir, "info", 4000)
        except Exception as exc:
            self._notice("无法打开日志目录：%s" % exc, "error", 4000)

    # ----------------------------------------------------------------- dialogs
    def _show_context_menu(self, event):
        try:
            self._context_menu.tk_popup(event.x_root, event.y_root)
        finally:
            self._context_menu.grab_release()

    def _open_raw_dialog(self):
        if not self.connected:
            self._notice("请先连接串口再发送原始字节", "warn", 2500)
            return
        if self._raw_win is not None and self._raw_win.winfo_exists():
            self._raw_win.lift()
            return
        win = tk.Toplevel(self.root)
        self._raw_win = win
        win.title("发送原始字节")
        win.configure(bg=BG)
        win.resizable(False, False)
        win.transient(self.root)
        win.geometry("560x250")
        try:
            win.iconphoto(True, self._icon)
        except Exception:
            pass
        body = tk.Frame(win, bg=BG)
        body.pack(fill="both", expand=True, padx=16, pady=14)
        self._label(body, "发送原始字节（十六进制）", fg=FG, font=FONT_UI_BOLD).pack(anchor="w")
        self._label(
            body,
            "支持空格、逗号、换行或连续偶数位；可写 0x 前缀。示例：1B 5B 32 4A = ESC[2J；0D = Enter；03 = Ctrl-C 原始字节。",
            fg=MUTED, font=FONT_UI_SMALL, justify="left", wraplength=520,
        ).pack(anchor="w", pady=(4, 8))
        entry_var = tk.StringVar(value="0D")
        entry = ttk.Entry(body, textvariable=entry_var, style="Dark.TEntry", font=FONT_MONO)
        entry.pack(fill="x", ipady=4)
        presets = tk.Frame(body, bg=BG)
        presets.pack(fill="x", pady=(8, 0))
        self._label(presets, "快捷填入：", fg=MUTED, font=FONT_UI_SMALL).pack(side="left")
        for label, value in (
            ("ESC[2J (清屏)", "1B 5B 32 4A"),
            ("ESC[H (光标归位)", "1B 5B 48"),
            ("Enter CR", "0D"),
            ("Tab", "09"),
            ("Ctrl-C 原始 03", "03"),
        ):
            ttk.Button(presets, text=label, style="Dark.TButton",
                       command=lambda v=value: entry_var.set(v)).pack(side="left", padx=(4, 0))
        err_var = tk.StringVar(value="")
        err_label = tk.Label(body, textvariable=err_var, fg=DANGER, bg=BG,
                             font=FONT_UI_SMALL, anchor="w")
        err_label.pack(fill="x", pady=(6, 0))

        def do_send(_event=None):
            try:
                data = parse_hex_bytes(entry_var.get())
            except ValueError as exc:
                err_var.set(str(exc))
                entry.focus_set()
                return
            if self._send_bytes(data, source="raw"):
                self._notice("已发送 %d 字节原始数据：%s" % (
                    len(data), data.hex(" ").upper()), "ok", 3000)
                close()
            else:
                err_var.set("发送失败：串口未连接或写入失败")

        def close(_event=None):
            try:
                win.grab_release()
            except Exception:
                pass
            win.destroy()
            self._raw_win = None
            self._focus_terminal()

        btn_row = tk.Frame(body, bg=BG)
        btn_row.pack(fill="x", pady=(10, 0))
        ttk.Button(btn_row, text="发送", style="Accent.TButton", command=do_send).pack(side="right")
        ttk.Button(btn_row, text="取消", style="Dark.TButton", command=close).pack(side="right", padx=(0, 8))
        entry.bind("<Return>", do_send)
        win.bind("<Escape>", close)
        win.protocol("WM_DELETE_WINDOW", close)
        win.update_idletasks()
        try:
            x = self.root.winfo_rootx() + max(0, (self.root.winfo_width() - win.winfo_width()) // 2)
            y = self.root.winfo_rooty() + max(0, (self.root.winfo_height() - win.winfo_height()) // 3)
            win.geometry("+%d+%d" % (x, y))
        except Exception:
            pass
        try:
            win.grab_set()
        except Exception:
            pass
        entry.focus_set()
        entry.selection_range(0, "end")

    def _show_help(self):
        if self._help_win is not None and self._help_win.winfo_exists():
            self._help_win.lift()
            return
        win = tk.Toplevel(self.root)
        self._help_win = win
        win.title("SerialShell 按键与限制")
        win.configure(bg=BG)
        win.geometry("760x600")
        win.transient(self.root)
        try:
            win.iconphoto(True, self._icon)
        except Exception:
            pass
        text = tk.Text(win, bg=TERM_BG, fg=FG, font=FONT_UI, wrap="word", bd=0,
                       padx=16, pady=14, insertwidth=0, highlightthickness=0,
                       selectbackground=SEL_BG)
        text.pack(fill="both", expand=True, padx=12, pady=12)
        content = """Mangguo SerialShell 使用说明（v%s）

【实时转发】每个可打印字符和功能键立即写入串口，不等待 Enter；客户端不做本地行缓冲、不本地回显，屏幕上看到的字符全部来自设备回显。

【按键 -> LetterShell 字节】
  Tab            09               补全命令（空行列出全部命令）
  Backspace      7F（_08 也可）   删除光标前一个字符
  Delete         1B 5B 33 7E     删除光标处字符（LetterShell 原生支持）
  ← / →          1B 5B 44 / 43   行内移动光标
  ↑ / ↓          1B 5B 41 / 42   历史命令（最近 5 条）
  Enter          0D (CR)         执行；不要发 CRLF，否则会触发两次 Enter
  Home / End     客户端用 90 次 ← / → 模拟（单行上限 84 字符）
  Ctrl+C         有选区时复制；无选区时客户端用 Home + Delete×90 取消当前行
  Ctrl+U         取消当前行（同上）
  Ctrl+V         粘贴并立即发送（换行统一转 CR）
  Ctrl+A         全选输出文本（GUI 习惯，不发送）
  Ctrl+L         清空本地显示（不发送；MCU 行缓冲不变）
  Ctrl+Shift+C   强制复制选区
  PageUp/PageDown 本地滚动历史
  F1             打开本帮助
  Esc            取消选区（不发送；LetterShell 无独立 Esc 绑定）

【LetterShell 原生不支持】
  Ctrl-C、Ctrl-L、Ctrl-A/E、Home/End、Insert、PageUp/PageDown、独立 Esc 均没有按键绑定；直接发送这些控制字节会被当作普通输入字符，可能污染当前命令行。本客户端对常用键做了安全的本地替代，且原始字节对话框可显式发送任意字节。
  Tab 双击帮助：固件未定义 SHELL_GET_TICK，因此只有单击补全，没有双击 Tab 帮助。

【显示】
  支持 CR/LF/BS/TAB，ESC[2J / ESC[H / ESC[K、光标移动与 16/256/真彩色 SGR；不认识的转义序列会被安全丢弃。屏幕固定 110 列 x 32 行，超出自动换行并保留 5000 行滚动历史。LF 同时回到行首，兼容只发 LF 的设备。

【连接】
  默认 COM8 / 115200 8N1；需手动点击“连接”，不会自动打开串口。DTR/RTS 默认关闭，可在连接前设置或连接后实时切换。
  如果提示被占用，请确认没有其他工具（如烧录器、另一个串口助手）正在使用该 COM 口。

【日志】
  点击“开始日志”后写入 Tools/SerialShell/logs/serial_YYYYMMDD_HHMMSS.log；每行带时间戳并转义控制字符，RX/TX 都记录。日志目录可在右键菜单打开。

【演示模式】
  start_serial_shell.bat --mock 使用内置 Mock LetterShell，不访问任何串口，可验证 Tab/Backspace/Delete/方向键与 ANSI 清屏。
""" % APP_VERSION
        text.insert("1.0", content)
        text.configure(state="disabled")

        def close(_event=None):
            try:
                win.destroy()
            except Exception:
                pass
            self._help_win = None
            self._focus_terminal()

        win.protocol("WM_DELETE_WINDOW", close)
        win.bind("<Escape>", close)
        ttk.Button(win, text="关闭", style="Dark.TButton", command=close).pack(
            side="bottom", anchor="e", padx=12, pady=(0, 10))
        self._help_win = win

    # -------------------------------------------------------------- smoke test
    def _run_smoke(self):
        if self._smoke_started:
            return
        self._smoke_started = True
        errors = []

        def pump():
            for _ in range(20):
                self._pump_events()
                self.root.update_idletasks()
                self.root.update()
                time.sleep(0.005)

        def check(condition, name, detail=""):
            if condition:
                print("SMOKE PASS: %s" % name)
            else:
                errors.append("%s %s" % (name, detail))
                print("SMOKE FAIL: %s %s" % (name, detail))

        pump()
        check(self.connected, "mock auto-connected")
        # 渲染器会裁掉行尾空格，因此提示符 "letter:/$ " 渲染为 "letter:/$"。
        check("letter:/$" in self.terminal.text(), "initial prompt rendered",
              repr(self.terminal.text()[:120]))
        # Ekf Tab 补全 + Enter，验证实时发送与回显
        for ch in "ek":
            self._handle_action(map_key(ch, ch))
        self._handle_action(map_key("Tab", "\t"))
        self._handle_action(map_key("space", " "))
        for ch in "status":
            self._handle_action(map_key(ch, ch))
        self._handle_action(map_key("Return", "\r"))
        pump()
        sent = list(self.link.sent)
        check(sent[:2] == [b"e", b"k"], "printable keys sent immediately", repr(sent[:6]))
        check(len(sent) >= 3 and sent[2] == b"\t", "Tab byte 0x09 sent", repr(sent[:4]))
        check(sent[-1] == b"\r", "Enter sent as CR only 0x0D", repr(sent[-3:]))
        check("ekf: task=" in self.terminal.text(), "Tab completion + command output rendered",
              repr(self.terminal.text()[-300:]))
        # Backspace / Delete / arrows 字节
        before = len(self.link.sent)
        self._handle_action(map_key("BackSpace", ""))
        self._handle_action(map_key("Delete", ""))
        self._handle_action(map_key("Left", ""))
        self._handle_action(map_key("Up", ""))
        pump()
        tail = list(self.link.sent)[before:]
        check(tail[:4] == [b"\x7f", b"\x1b[3~", b"\x1b[D", b"\x1b[A"],
              "Backspace/Delete/Left/Up byte mapping", repr(tail[:4]))
        # 取消当前行（Ctrl+C 无选区 -> 客户端 Home + Delete×90），再验证 clear 输出
        self._handle_action(map_key("c", "", 0x4))
        pump()
        self._send_quick("clear")
        pump()
        screen = "\n".join(self.terminal.screen_lines())
        check("letter:/$" in screen, "ANSI clear screen (ESC[2J/H) rendered prompt",
              repr(screen[-120:]))
        check("\x1b" not in screen and "[2J" not in screen, "no escape garbage on screen")
        # 原始字节（用 "heap\\r" 避免把 ESC[2J 当作 LetterShell 输入键序列）
        check(self._send_raw_hex("68 65 61 70 0D") is True, "raw hex bytes sent")
        pump()
        check("FreeRTOS heap free=" in self.terminal.text(), "raw bytes executed as command")
        # 日志
        self._start_logging()
        self._send_quick("heap")
        pump()
        log_path = self._last_log_path
        self._stop_logging(quiet=True)
        log_ok = False
        log_excerpt = ""
        if log_path and os.path.exists(log_path):
            with open(log_path, "r", encoding="utf-8") as f:
                log_excerpt = f.read()
            log_ok = '] TX "' in log_excerpt and '] RX "' in log_excerpt and "heap" in log_excerpt
        check(log_ok, "timestamped RX/TX log written", log_path or "no log file")
        if errors:
            self.exit_code = 1
            print("SMOKE RESULT: FAIL (%d)" % len(errors))
        else:
            self.exit_code = 0
            print("SMOKE RESULT: PASS")
            if log_excerpt:
                first = log_excerpt.splitlines()[:3]
                print("SMOKE LOG: " + " | ".join(first))
        self.root.after(50, self._on_close)

    # ------------------------------------------------------------------- close
    def _on_close(self):
        if self._closed:
            return
        self._closed = True
        self._closing = True
        for job in (self._poll_job, self._notice_job, self._focus_job):
            if job is not None:
                try:
                    self.root.after_cancel(job)
                except Exception:
                    pass
        self._poll_job = None
        self._notice_job = None
        self._focus_job = None
        self._stop_logging(quiet=True)
        link = self.link
        self.link = None
        self.connected = False
        if link is not None:
            try:
                link.close()
            except Exception:
                pass
        try:
            self.root.destroy()
        except Exception:
            pass


def _human_bytes(count):
    if count < 1024:
        return str(count)
    if count < 1024 * 1024:
        return "%.1fK" % (count / 1024.0)
    return "%.1fM" % (count / (1024.0 * 1024.0))


def parse_args(argv=None):
    parser = argparse.ArgumentParser(
        description="Mangguo SerialShell — LetterShell 实时串口终端")
    parser.add_argument("--port", default=DEFAULT_PORT,
                        help="串口名（默认 COM8）")
    parser.add_argument("--baud", type=int, default=DEFAULT_BAUD,
                        help="波特率（默认 115200）")
    parser.add_argument("--mock", "--demo", dest="mock", action="store_true",
                        help="演示模式：内置 Mock LetterShell，不访问任何串口")
    parser.add_argument("--smoke-test", action="store_true",
                        help="启动后执行自动冒烟测试并退出（隐含 --mock，不访问串口）")
    parser.add_argument("--no-port-scan", action="store_true",
                        help="启动时不枚举本机串口（测试/无串口环境）")
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_args(argv)
    try:
        root = tk.Tk()
    except tk.TclError as exc:
        print("无法启动图形界面（需要 Windows 桌面与 Tkinter）：%s" % exc, file=sys.stderr)
        return 2
    app = SerialShellApp(
        root,
        port=args.port,
        baud=args.baud,
        mock_mode=args.mock or args.smoke_test,
        smoke_test=args.smoke_test,
        no_port_scan=args.no_port_scan,
    )
    root.mainloop()
    return app.exit_code


if __name__ == "__main__":
    sys.exit(main())
