# -*- coding: utf-8 -*-
"""真实串口链路（pyserial）与端口枚举。

线程模型：
  * 一个 IO 线程同时负责“先发送排队字节、再读串口”（读超时 10 ms）；
    因此按键到发送的延迟最多约 10 ms，界面线程永远不会阻塞在串口读写上；
  * pyserial 的 open/close/DTR/RTS 由界面线程调用，使用锁保护；
  * IO 线程通过 self.events 队列上报 ("rx", bytes) / ("error", str) / ("notice", str)；
    界面线程用 Tk after 轮询，绝不在工作线程里碰 Tk 控件。
"""

import os
import queue
import sys
import threading

# 优先使用随软件附带的 pyserial（Tools/SerialShell/vendor），避免用户额外安装。
_HERE = os.path.dirname(os.path.abspath(__file__))
_VENDOR = os.path.join(_HERE, "vendor")
if os.path.isdir(_VENDOR) and _VENDOR not in sys.path:
    sys.path.insert(0, _VENDOR)

try:
    import serial
    from serial.tools import list_ports
except ImportError as exc:  # pragma: no cover - 环境缺失时给出可操作提示
    serial = None  # type: ignore
    list_ports = None  # type: ignore
    _IMPORT_ERROR = exc
else:
    _IMPORT_ERROR = None

DEFAULT_PORT = "COM8"
DEFAULT_BAUD = 115200
COMMON_BAUDS = [9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600]
# 固件 USART1 为 8N1、无硬件流控（Core/Src/usart.c），因此固定 8N1。
FIXED_FORMAT = "8N1"


class SerialLinkError(Exception):
    """串口打开/发送失败。"""


def pyserial_available():
    return serial is not None


def import_error_message():
    if _IMPORT_ERROR is None:
        return ""
    return (
        "无法导入 pyserial（%s）。请确认 Tools/SerialShell/vendor/serial 存在；"
        "或执行: py -3 -m pip install --target Tools\\SerialShell\\vendor pyserial"
        % (_IMPORT_ERROR,)
    )


def list_serial_ports():
    """只读枚举本机串口，不打开任何端口。

    返回 [{"device": "COM8", "description": "..."}]，按 COM 数字自然排序。
    """
    if list_ports is None:
        return []
    result = []
    try:
        for info in list_ports.comports():
            result.append({
                "device": info.device,
                "description": info.description or "",
                "hwid": getattr(info, "hwid", "") or "",
            })
    except Exception:
        return []

    def sort_key(item):
        device = item["device"].upper()
        digits = "".join(ch for ch in device if ch.isdigit())
        try:
            number = int(digits) if digits else 10 ** 9
        except ValueError:
            number = 10 ** 9
        return (device.startswith("COM") is False, number, device)

    result.sort(key=sort_key)
    return result


def describe_port(device, ports=None):
    """返回端口的描述文本（仅用于状态栏展示）。"""
    for item in ports if ports is not None else list_serial_ports():
        if item["device"].upper() == str(device).upper():
            return item.get("description", "")
    return ""


class SerialLink(object):
    """pyserial 后台 IO 线程封装；接口与 MockShellLink 对齐。"""

    def __init__(self):
        self.events = queue.Queue()
        self._serial = None
        self._thread = None
        self._stop = threading.Event()
        self._tx_queue = queue.Queue()
        self._lock = threading.RLock()
        self._is_open = False
        self.port = ""
        self.baudrate = DEFAULT_BAUD
        self.dtr = False
        self.rts = False
        self.warnings = []

    # ---------------------------------------------------------------- lifecycle
    @property
    def is_open(self):
        return bool(self._is_open)

    def open(self, port, baudrate=DEFAULT_BAUD, dtr=False, rts=False):
        """打开串口并启动 IO 线程。失败抛出 SerialLinkError（中文原因）。"""
        if serial is None:
            raise SerialLinkError(import_error_message())
        port = (port or "").strip()
        if not port:
            raise SerialLinkError("端口不能为空：请填写 COM 号（默认 COM8）或点击“刷新”")
        try:
            baud = int(baudrate)
        except (TypeError, ValueError):
            raise SerialLinkError("波特率必须是整数（默认 115200）")
        if baud <= 0:
            raise SerialLinkError("波特率必须大于 0")

        if self._is_open:
            return

        kwargs = dict(
            baudrate=baud,
            bytesize=serial.EIGHTBITS,
            parity=serial.PARITY_NONE,
            stopbits=serial.STOPBITS_ONE,
            timeout=0.01,
            write_timeout=0.5,
            xonxoff=False,
            rtscts=False,
            dsrdtr=False,
        )
        # 允许测试/高级用户使用 pyserial 的 URL（如 loop://），普通 COM 口走 Serial。
        try:
            if "://" in port:
                ser = serial.serial_for_url(port, **kwargs)
            else:
                ser = serial.Serial(port=port, **kwargs)
        except Exception as exc:
            raise SerialLinkError(
                "无法打开 %s：%s\n请检查：COM 号是否正确、设备是否插好、是否被其他程序占用（例如正在使用 COM8 的烧录/测试工具）。"
                % (port, exc)
            )

        warnings = []
        # DTR/RTS：固件 USART1 不使用硬件流控，这里只控制 USB-UART 桥的握手引脚。
        # 默认都关闭，避免某些带自动复位电路的板子被意外复位；需要时可在界面上勾选。
        for name, value in (("dtr", bool(dtr)), ("rts", bool(rts))):
            try:
                setattr(ser, name, value)
            except Exception as exc:
                warnings.append("%s 设置失败：%s" % (name.upper(), exc))
        if warnings:
            for warning in warnings:
                self.events.put(("notice", warning))

        with self._lock:
            self._serial = ser
        self.port = port
        self.baudrate = baud
        self.dtr = bool(dtr)
        self.rts = bool(rts)
        self.warnings = list(warnings)
        self._stop.clear()
        while not self._tx_queue.empty():
            try:
                self._tx_queue.get_nowait()
            except queue.Empty:
                break
        self._is_open = True
        self._thread = threading.Thread(target=self._io_loop, name="SerialShell-IO", daemon=True)
        self._thread.start()

    def close(self):
        """停止 IO 线程并关闭串口；可重复调用。"""
        was_open = self._is_open or self._thread is not None
        self._is_open = False
        self._stop.set()
        thread = self._thread
        if thread is not None and thread.is_alive():
            thread.join(timeout=1.5)
        with self._lock:
            ser = self._serial
            self._serial = None
            if ser is not None:
                try:
                    ser.close()
                except Exception:
                    pass
        self._thread = None
        if was_open:
            # 清掉队列里可能残留的旧事件，避免断开后仍被处理。
            self._drain_events()
            self.events.put(("closed", ""))

    def _drain_events(self):
        while True:
            try:
                self.events.get_nowait()
            except queue.Empty:
                return

    # ------------------------------------------------------------------- io
    def _io_loop(self):
        ser = self._serial
        while not self._stop.is_set():
            # 1) 先发排队数据，保证按键延迟不超过一次 read 超时（约 10 ms）。
            while True:
                try:
                    item = self._tx_queue.get_nowait()
                except queue.Empty:
                    break
                if item is None:
                    return
                if item[0] == "data":
                    data = item[1]
                    try:
                        with self._lock:
                            ser.write(data)
                    except Exception as exc:
                        if not self._stop.is_set():
                            self.events.put(("error", "串口发送失败：%s" % exc))
                        self._stop.set()
                        return
                elif item[0] == "ctl":
                    _, name, value = item
                    try:
                        setattr(ser, name, bool(value))
                        self.events.put((
                            "notice",
                            "%s 已%s" % (name.upper(), "置高" if value else "置低"),
                        ))
                    except Exception as exc:
                        self.events.put(("notice", "%s 设置失败：%s" % (name.upper(), exc)))
            # 2) 读取可用数据；无数据时最多阻塞 10 ms，然后回头处理发送队列。
            try:
                with self._lock:
                    waiting = int(getattr(ser, "in_waiting", 0) or 0)
                    data = ser.read(min(waiting, 4096) if waiting > 0 else 1)
            except Exception as exc:
                if not self._stop.is_set():
                    self.events.put(("error", "串口读取失败（设备可能已拔出）：%s" % exc))
                self._stop.set()
                return
            if data:
                self.events.put(("rx", bytes(data)))

    # -------------------------------------------------------------------- api
    def send(self, data):
        """把字节排入发送队列（非阻塞）。未连接时抛出 SerialLinkError。"""
        if not self._is_open:
            raise SerialLinkError("串口未连接")
        if isinstance(data, str):
            data = data.encode("utf-8")
        data = bytes(data)
        if not data:
            return 0
        self._tx_queue.put(("data", data))
        return len(data)

    def set_dtr(self, value):
        self.dtr = bool(value)
        if self._is_open:
            self._tx_queue.put(("ctl", "dtr", self.dtr))

    def set_rts(self, value):
        self.rts = bool(value)
        if self._is_open:
            self._tx_queue.put(("ctl", "rts", self.rts))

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


if __name__ == "__main__":  # 手动枚举检查：python serial_link.py
    if serial is None:
        print(import_error_message())
        sys.exit(1)
    ports = list_serial_ports()
    if not ports:
        print("未发现串口")
    for item in ports:
        print("%-8s  %s" % (item["device"], item["description"]))
