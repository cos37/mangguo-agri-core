# -*- coding: utf-8 -*-
"""SerialLink 回环测试：用 pyserial 的 loop:// 虚拟串口，不打开任何真实 COM 口。"""

import os
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
for path in (ROOT, os.path.join(ROOT, "vendor")):
    if path not in sys.path:
        sys.path.insert(0, path)

import serial_link  # noqa: E402
from serial_link import SerialLink, SerialLinkError, list_serial_ports  # noqa: E402


def collect_until(link, predicate, timeout=2.0):
    deadline = time.time() + timeout
    data = b""
    events = []
    while time.time() < deadline:
        event = link.poll_event()
        if event is None:
            time.sleep(0.005)
            continue
        events.append(event)
        if event[0] == "rx":
            data += event[1]
            if predicate(data):
                break
        elif event[0] == "error":
            raise AssertionError("link error: %s" % event[1])
    return data, events


class LoopbackTests(unittest.TestCase):
    def test_loopback_roundtrip_and_close(self):
        link = SerialLink()
        link.open("loop://", 115200, dtr=False, rts=False)
        try:
            self.assertTrue(link.is_open)
            self.assertEqual(link.send(b"hello"), 5)
            data, _ = collect_until(link, lambda d: b"hello" in d)
            self.assertEqual(data, b"hello")
            # 发送二进制/转义字节也按原样回环
            payload = b"\x1b[3~\r\x09\x7f\x00\xff"
            link.send(payload)
            data, _ = collect_until(link, lambda d: len(d) >= len(payload))
            self.assertEqual(data, payload)
        finally:
            link.close()
        self.assertFalse(link.is_open)
        link.close()  # 可重复关闭
        with self.assertRaises(SerialLinkError):
            link.send(b"x")

    def test_dtr_rts_control(self):
        link = SerialLink()
        link.open("loop://", 115200, dtr=True, rts=False)
        try:
            self.assertTrue(link.dtr)
            self.assertFalse(link.rts)
            link.set_dtr(False)
            link.set_rts(True)
            self.assertFalse(link.dtr)
            self.assertTrue(link.rts)
            deadline = time.time() + 2.0
            notices = []
            while time.time() < deadline and len(notices) < 2:
                event = link.poll_event()
                if event is None:
                    time.sleep(0.005)
                    continue
                if event[0] == "notice":
                    notices.append(event[1])
            joined = " | ".join(notices)
            self.assertIn("DTR", joined)
            self.assertIn("RTS", joined)
        finally:
            link.close()

    def test_invalid_open_arguments(self):
        link = SerialLink()
        with self.assertRaises(SerialLinkError):
            link.open("", 115200)
        with self.assertRaises(SerialLinkError):
            link.open("loop://", "not-a-baud")
        with self.assertRaises(SerialLinkError):
            link.open("loop://", -1)
        self.assertFalse(link.is_open)

    def test_send_without_open(self):
        link = SerialLink()
        with self.assertRaises(SerialLinkError):
            link.send(b"hi")

    def test_port_enumeration_is_read_only(self):
        ports = list_serial_ports()
        self.assertIsInstance(ports, list)
        for item in ports:
            self.assertIn("device", item)
            self.assertTrue(item["device"].upper().startswith("COM") or item["device"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
