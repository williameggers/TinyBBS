#!/usr/bin/env python3
"""Cursor keys through the terminal filter, on a card of its own.

    python3 /tmp/opencode/keys_check.py <telnet-port>

Run it from tools/test/run-telnet-tests.sh (which starts a server per case): a caller signs up,
posts a long message, opens it in the reader and presses the down arrow. The arrow must still
scroll a row, while a cursor report must never be typed onto the screen.
"""
import re
import socket
import sys
import time

IAC, DONT, DO, WONT, WILL, SB, SE = 255, 254, 253, 252, 251, 250, 240
ANSI_RE = re.compile(rb"\x1b\[[0-9;?]*[A-Za-z]|\xff\xfa.*?\xff\xf0|\xff[\xfb\xfc\xfd\xfe].", re.S)


class Term:
    def __init__(self, host, port, terminal):
        self.sock = socket.create_connection((host, port), timeout=6)
        self.sock.setblocking(False)
        self.raw = bytearray()
        self.terminal = terminal

    def pump(self, seconds=1.2, report=None):
        stop = time.time() + seconds
        while time.time() < stop:
            try:
                d = self.sock.recv(4096)
            except (BlockingIOError, ConnectionResetError, BrokenPipeError, OSError):
                d = b""
            if d:
                self.raw += d
                try:
                    if b"\xff\xfd\x18" in d:
                        self.sock.send(bytes([IAC, WILL, 24]))
                        self.sock.send(bytes([IAC, SB, 24, 0]) + self.terminal.encode() + bytes([IAC, SE]))
                    if b"\xff\xfd\x2a" in d:
                        self.sock.send(bytes([IAC, WONT, 42]))
                except OSError:
                    pass
            time.sleep(0.02)
        if report:
            try:
                self.sock.send(report)
            except OSError:
                return
            time.sleep(0.2)
            self.pump(0.6)

    def keys(self, text, wait=0.8):
        try:
            self.sock.send(text if isinstance(text, bytes) else text.encode())
        except OSError:
            return          # the line closed (a goodbye does that): nothing left to check
        time.sleep(0.15)
        self.pump(wait)

    def visible(self):
        return ANSI_RE.sub(b"", bytes(self.raw))

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 12542
    host = "127.0.0.1"
    fails = []

    for terminal, want in (("XTERM256COLOR", "utf8"), ("ANSI", "cp437")):
        t = Term(host, port, terminal)
        t.pump(1.5, report=b"\x1b[24;80R")
        vis = t.visible()
        if b"Terminal (1, 2 or 3" in vis:
            # The name and the cursor report say nothing about the code page, so the board asks.
            t.keys(("2" if want == "utf8" else "1") + "\r", wait=1.0)
            vis = t.visible()
        utf, cp = vis.count("█".encode()), vis.count(bytes([0xDB]))
        page = "utf8" if utf and not cp else ("cp437" if cp and not utf else "mixed")
        leaked = b"[24;80" in vis
        print(f"{terminal}: page={page} (want {want}) report-leak={leaked} -> {'ok' if page == want and not leaked else 'FAIL'}")
        if page != want or leaked:
            fails.append(terminal)
        t.pump(1.0, report=b"\x1b[9;33R")     # late report: still must not be typed
        if b"[9;33" in t.visible()[-500:]:
            print(f"  FAIL {terminal}: a late report was typed")
            fails.append(terminal + " late")
        t.close()
        time.sleep(0.5)

    t = Term(host, port, "ANSI")
    t.pump(1.6)
    for step in ["N", "KEYSANE\r", "walkpass7\r", "Probe Person\r", "Probeville\r", "\r", "M", "W", "\r", "Keys probe\r"]:
        t.keys(step, wait=0.7)
    for i in range(28):
        t.keys(f"line {i}\r", wait=0.25)
    t.keys("/S\r", wait=1.2)
    t.keys("L", wait=1.0)
    t.keys("\r", wait=1.4)
    before = t.visible()[-200:]
    opened = b"Q back" in before or b"SPACE" in before
    t.keys(b"\x1b[B", wait=1.2)
    after = t.visible()[-200:]
    print(f"reader opened: {opened}  down arrow scrolled: {before != after}  no fragment typed: {b'[B' not in after[-120:]}")
    if not opened or before == after:
        fails.append("cursor key in the reader")
    t.keys("Q")
    t.keys("X")
    t.keys("G")
    t.close()
    print("PASS" if not fails else f"FAIL: {fails}")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
