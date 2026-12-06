#!/usr/bin/env python3
"""Does a caller's cursor report stay off the screen? (the stray "[24;80R" bug)

    python3 tools/test/probe_leak_check.py [host] [port]

Connects the way SyncTERM does - answers the terminal-type negotiation, then sends ESC[<row>;<col>R
at a few different moments, including after the board has already drawn the login screen - and
checks that no part of the report is ever echoed as text.
"""
import re
import socket
import sys
import time

IAC, DONT, DO, WONT, WILL, SB, SE = 255, 254, 253, 252, 251, 250, 240
REPORT = b"\x1b[24;80R"      # the cursor position report a terminal sends back
ANSI = re.compile(rb"\x1b\[[0-9;?]*[A-Za-z]|\xff[\xfb\xfc\xfd\xfe][\x00-\xff]|\xff\xfa.*?\xff\xf0", re.S)


def line(host, port, report_after, type_after=0.01):
    """One caller: it answers the negotiation the way SyncTERM does, then reports its cursor
    `report_after` seconds after the login screen appears."""
    sock = socket.create_connection((host, port), timeout=6)
    sock.setblocking(False)
    raw, t0, typed, answered = bytearray(), time.time(), False, False
    def pump(seconds):
        nonlocal typed, answered
        stop = time.time() + seconds
        while time.time() < stop:
            try:
                d = sock.recv(4096)
            except BlockingIOError:
                d = b""
            if d:
                raw.extend(d)
                if b"\xff\xfd\x18" in d and not answered:      # DO TERMINAL-TYPE
                    answered = True
                    sock.send(bytes([IAC, WILL, 24]))
                    sock.send(bytes([IAC, SB, 24, 0]) + b"ANSI" + bytes([IAC, SE]))
                if b"\xff\xfd\x2a" in d:                        # DO CHARSET: not our thing
                    sock.send(bytes([IAC, WONT, 42]))
                if not typed and b"Goodbye?" in ANSI.sub(b"", d):
                    typed = True
                    if report_after >= 0:
                        time.sleep(report_after)
                        sock.send(REPORT)
            time.sleep(0.02)
    pump(3.0)
    if not answered:
        return bytes(raw)          # nothing to judge: the board never asked us anything
    # And the keys a caller would press next: does the line still work?
    sock.send(b"N")
    pump(0.6)
    sock.send(b"REPORTER\r")
    pump(0.8)
    sock.close()
    return bytes(raw)


def main():
    host = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 2323
    failures = 0
    for delay in (0.0, 0.05, 0.5, 2.0):
        raw = line(host, port, delay)
        visible = ANSI.sub(b"", raw)
        leaked = b"[24;80R" in visible or b"24;80" in visible or b"80R" in visible
        ok = not leaked and b"Handle" in visible
        print(f"report sent {delay:>4}s after the screen: leaked={leaked} reached the handle prompt={b'Handle' in visible} -> {'ok' if ok else 'FAIL'}")
        if not ok:
            failures += 1
            print("   visible tail: " + repr(visible[-120:]))
    print("PASS" if not failures else f"{failures} case(s) leaked the report")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
