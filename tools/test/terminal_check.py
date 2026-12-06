#!/usr/bin/env python3
"""Watch what a TinyBBS Telnet line actually gets on the wire.

    ./server/build/tinybbs-server --root /tmp/card --web shared/web \\
        --http 127.0.0.1:18472 --telnet 127.0.0.1:12372 &
    python3 tools/test/terminal_check.py 127.0.0.1 12372

Four pretend callers on one board: a SyncTERM that names itself ANSI, a PuTTY that names
itself, a client that answers the RFC 2066 charset with UTF-8, and one that says nothing at all
(netcat) and is then asked - and answers "plain text". It prints which code page the welcome art
arrived in and whether escapes were stripped. Exit code 0 = every case got what it should.
"""
import re
import socket
import sys
import time

IAC, DONT, DO, WONT, WILL, SB, SE = 255, 254, 253, 252, 251, 250, 240
BLOCK = "█".encode()          # UTF-8 full block, what the card's art is stored as
BLOCK_CP437 = bytes([0xDB])   # the same glyph as the DOS screen drew it


class Line:
    """A pretend Telnet client: reads, answers negotiation the way it was told to."""

    def __init__(self, host, port, kind):
        self.kind = kind
        self.sock = socket.create_connection((host, port), timeout=5)
        self.sock.setblocking(False)
        self.raw = bytearray()   # everything after the negotiation, byte for byte
        self.replies = []

    def read(self, quiet=0.4, limit=4.0):
        start = last = time.time()
        while time.time() - start < limit:
            try:
                chunk = self.sock.recv(4096)
                if not chunk:
                    break
                self.raw += chunk
                last = time.time()
                self._answer()      # a real client answers IAC as it arrives, not after a pause
            except BlockingIOError:
                if (self.raw and time.time() - last >= quiet) or (not self.raw and time.time() - start >= 2.5):
                    break
                time.sleep(0.02)
        self._answer()

    def _answer(self):
        """Strip the negotiation from what was read, answering it the way this kind would."""
        i, keep = 0, bytearray()
        while i < len(self.raw):
            b = self.raw[i]
            if b == IAC and i + 1 < len(self.raw):
                cmd = self.raw[i + 1]
                if cmd in (DO, DONT, WILL, WONT) and i + 2 < len(self.raw):
                    self._negotiate(cmd, self.raw[i + 2])
                    i += 3
                    continue
                if cmd == SB:
                    end = self.raw.find(bytes([IAC, SE]), i)
                    if end < 0:
                        i = len(self.raw)
                        continue
                    self._sub(self.raw[i + 2], self.raw[i + 3:end])
                    i = end + 2
                    continue
                i += 2
                continue
            keep.append(b)
            i += 1
        self.raw = keep

    def _negotiate(self, cmd, option):
        if cmd in (DO, WILL):
            if option == 24 and self.kind in ("sync", "putty"):   # TERMINAL-TYPE
                self.sock.send(bytes([IAC, WILL, 24]))
                return
            if option == 24 and self.kind == "charset-utf8":
                # A client that knows only RFC 2066: it will not name its terminal, but it will
                # name its code page. The board must believe the charset, not guess from nothing.
                self.sock.send(bytes([IAC, WONT, 24]))
                return
            if option == 42 and self.kind == "charset-utf8":       # CHARSET
                self.sock.send(bytes([IAC, WILL, 42]))
                return
            self.sock.send(bytes([IAC, WONT if cmd == DO else DONT, option]))
        self.replies.append(("neg", cmd, option))

    def _sub(self, option, payload):
        self.replies.append(("sub", option, bytes(payload)))
        if option == 24 and payload and payload[0] == 1 and self.kind in ("sync", "putty"):
            name = b"ANSI" if self.kind == "sync" else b"PuTTY"
            self.sock.send(bytes([IAC, SB, 24, 0]) + name + bytes([IAC, SE]))
        if option == 42 and payload and payload[0] == 1 and self.kind == "charset-utf8":
            # RFC 2066: answer a REQUEST with ACCEPTED and the name the terminal is using.
            self.sock.send(bytes([IAC, SB, 42, 2]) + b"UTF-8" + bytes([IAC, SE]))

    def send(self, text):
        self.sock.send(text.encode())
        self.read()

    def here(self):
        """Where the captured bytes stand now, for a check of what came after a key."""
        return len(self.raw)


def report(name, raw, want):
    utf = raw.count(BLOCK)
    cp = raw.count(BLOCK_CP437)
    asked = b"did not say what it draws" in raw
    escapes = b"\x1b[" in raw
    print(f"{name}:")
    print(f"  UTF-8 blocks: {utf}   CP437 0xDB blocks: {cp}   ANSI escapes: {escapes}   board asked: {asked}")
    if want == "asked":
        ok = asked
    elif want == "plain":
        ok = not escapes and bool(raw)
    else:
        ok = (cp > 0 and utf == 0) if want == "cp437" else (utf > 0 and cp == 0)
    print(f"  expected {want}: {'ok' if ok else 'NOT AS EXPECTED'}")
    return ok


def main():
    host = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 12372
    results = []
    for kind, want in (("sync", "cp437"), ("putty", "utf8"), ("charset-utf8", "utf8"), ("silent", "asked")):
        line = Line(host, port, kind)
        line.read()
        time.sleep(0.6)      # let the answer and any follow-up screen arrive
        line.read()
        asked = sorted({item[1] for item in line.replies if len(item) > 1 and item[1] in (24, 42)})
        print(f"  the board asked about options: {asked}")
        results.append(report(kind, bytes(line.raw), want))
        if kind == "silent":  # the board asked what this terminal draws: say plain text
            mark = line.here()
            line.send("3")
            line.read()
            results.append(report("silent (answered 3: plain)", bytes(line.raw[mark:]), "plain"))
        line.sock.close()
    print("PASS" if all(results) else "FAIL")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
