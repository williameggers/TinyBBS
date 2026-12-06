#!/usr/bin/env python3
"""Does the node chat's bar stay on the caller's last row?

Run against a disposable server card copy, never a live board:

    ./server/build/tinybbs-server --root /tmp/card --web shared/web \\
        --http 127.0.0.1:18473 --telnet 127.0.0.1:12373 &
    python3 tools/test/chat_bar_check.py 127.0.0.1 12373

The bar used to be held in place with a scroll region (ESC[1;23r) and a saved cursor
(ESC s / ESC u). A terminal that follows the ANSI-BBS subset - SyncTERM's ANSI filter - has
neither, so every line typed walked the bar one row up until it was gone. These checks draw
what the board sends onto a screen model that ignores exactly those sequences, and then prove
the bar never moves. They also fail if the board starts leaning on them again.

Two pretend callers on one board, at a terminal height of your choosing (--rows=24 is the
default, and 25 is what a full SyncTERM window is). Exit code 0 = the bar held.
"""
import re
import socket
import sys
import time

IAC, DONT, DO, WONT, WILL, SB, SE = 255, 254, 253, 252, 251, 250, 240
CODEC = {"utf8": "utf-8", "cp437": "cp437"}
PLAIN = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")   # the board's escapes, off the decoded text

rows_want = 24
page = "cp437"
for arg in sys.argv[3:]:
    if arg.startswith("--rows="):
        rows_want = int(arg.split("=", 1)[1])
    if arg.startswith("--page="):
        page = arg.split("=", 1)[1]


class Screen:
    """80 columns, `rows` lines. An ANSI-BBS filter's set of escapes and nothing else.

    ESC[top;bottomr (DECSTBM) and ESC s / ESC u are deliberately NOT implemented: a line that
    needs them to hold a bar in place is the bug this file exists to catch. They are counted
    instead, so the check can say which ones the board sent.
    """

    def __init__(self, rows, cols=80):
        self.rows, self.cols = rows, cols
        self.grid = [[" "] * cols for _ in range(rows)]
        self.x = self.y = 0
        self.region = 0          # DECSTBM uses: counted, never obeyed
        self.save = 0            # ESC s / ESC u uses: counted, never obeyed
        self.partial = b""

    def feed(self, data):
        data = self.partial + data
        self.partial = b""
        i, run = 0, bytearray()
        while i < len(data):
            b = data[i]
            if b != 0x1b:
                run.append(b)                       # whole runs decode at once: a UTF-8 glyph
                i += 1                              # arrives in three bytes
                continue
            if run:
                self.text(bytes(run)); run = bytearray()
            if i + 1 >= len(data):
                self.partial = data[i:]
                break
            nxt = data[i + 1]
            if nxt == ord("["):
                j = i + 2
                while j < len(data) and not (0x40 <= data[j] <= 0x7e):
                    j += 1
                if j >= len(data):
                    self.partial = data[i:]
                    break
                self.csi(data[i + 2:j], chr(data[j]))
                i = j + 1
                continue
            if nxt in (ord("s"), ord("u")):
                self.save += 1                      # counted only: a bar may not depend on this
                i += 2
                continue
            i += 2                                  # any other two-byte escape draws nothing here
        if run:
            self.text(bytes(run))

    def text(self, chunk):
        for ch in chunk.decode(CODEC[page], "replace"):
            if ch == "\r":
                self.x = 0
            elif ch == "\n":
                self.y += 1
            elif ch == "\b":
                self.x = max(0, self.x - 1)
            elif ch == "\t":
                self.x = min(self.cols - 1, (self.x + 8) & ~7)
            elif ch >= " ":
                self.grid[self.place()][self.x] = ch
                self.x += 1
            self.wrap()

    def place(self):
        if self.y >= self.rows:
            self.grid.pop(0)
            self.grid.append([" "] * self.cols)
            self.y = self.rows - 1
        return self.y

    def wrap(self):
        if self.x >= self.cols:
            self.x = 0
            self.y += 1
            self.place()

    def csi(self, params, final):
        p = params.decode("ascii", "replace")
        n = int(re.match(r"\d+", p).group()) if re.match(r"\d+", p) else 0
        args = [int(v) if v else 0 for v in p.split(";")] if p else []
        if final == "H" or final == "f":
            self.y = max(0, min(self.rows - 1, (args[0] if args else 1) - 1))
            self.x = max(0, min(self.cols - 1, (args[1] if len(args) > 1 else 1) - 1))
        elif final == "J":
            if not args or args[0] == 2:
                self.grid = [[" "] * self.cols for _ in range(self.rows)]
            elif args and args[0] == 0:
                for c in range(self.x, self.cols): self.grid[self.place()][c] = " "
        elif final == "K":
            mode = args[0] if args else 0
            line = self.grid[self.place()]
            span = range(self.x, self.cols) if mode == 0 else (range(0, self.x + 1) if mode == 1 else range(self.cols))
            for c in span:
                if c < self.cols: line[c] = " "
        elif final == "A": self.y = max(0, self.y - (n or 1))
        elif final == "B": self.y = min(self.rows - 1, self.y + (n or 1))
        elif final == "C": self.x = min(self.cols - 1, self.x + (n or 1))
        elif final == "D": self.x = max(0, self.x - (n or 1))
        elif final == "G": self.x = max(0, min(self.cols - 1, (n or 1) - 1))
        elif final == "r": self.region += 1     # counted only: a bar may not need this
        # colours, erases and the rest change ink, not where a row of text lands

    def line(self, number):
        return "".join(self.grid[number - 1]).rstrip()

    def bottom(self):
        return self.line(self.rows)

    def dump(self):
        return "\n".join(f"{i + 1:2d}|{self.line(i + 1)}" for i in range(self.rows))


class Caller:
    """A Telnet line that answers the probe with its screen size and refuses the rest."""

    def __init__(self, host, port, name, rows):
        self.name, self.rows = name, rows
        self.sock = socket.create_connection((host, port), timeout=5)
        self.sock.setblocking(False)
        self.screen = Screen(rows)
        self.raw = b""
        self.seen = ""
        self.asked = 0           # cursor reports answered: the board learns our height from them
        self.key_at = 0.0

    def _pump(self, quiet=0.4, limit=5.0):
        start = last = time.time()
        got = bytearray()
        while time.time() - start < limit:
            try:
                chunk = self.sock.recv(65536)
                if not chunk:
                    break
                got += chunk
                last = time.time()
            except BlockingIOError:
                if (got and time.time() - last >= quiet) or (not got and time.time() - start >= 2.5):
                    break
                time.sleep(0.02)
        return bytes(got)

    def _handle(self, data):
        i, keep = 0, bytearray()
        while i < len(data):
            b = data[i]
            if b == IAC and i + 1 < len(data):
                cmd = data[i + 1]
                if cmd in (DO, DONT, WILL, WONT) and i + 2 < len(data):
                    if cmd in (DO, WILL):
                        self.sock.send(bytes([IAC, WONT if cmd == DO else DONT, data[i + 2]]))
                    i += 3
                    continue
                if cmd == SB:
                    j = data.find(bytes([IAC, SE]), i)
                    i = j + 2 if j >= 0 else len(data)
                    continue
                i += 2
                continue
            keep.append(b)
            i += 1
        return bytes(keep)

    def read(self, quiet=0.4, limit=5.0):
        out = self._handle(self._pump(quiet, limit))
        self.raw += out
        # Answer every cursor-position report the board sent, even one cut in half by TCP:
        # the reply is how the board learns this screen's height (net/telnet.h).
        while self.asked < self.raw.count(b"\x1b[6n"):
            self.asked += 1
            self.sock.send(("\x1b[%d;%dR" % (self.rows, 80)).encode(CODEC[page]))
        self.screen.feed(out)
        self.seen = PLAIN.sub("", out.decode(CODEC[page], "replace"))
        return self.seen

    def send(self, keys, quiet=0.4):
        self.sock.send(keys.encode(CODEC[page]))
        return self.read(quiet)

    def wait(self, needle, limit=6.0):
        start = time.time()
        while time.time() - start < limit:
            if needle in self.seen:
                return True
            self.read(0.2, 1.2)
        return needle in self.seen

    def key(self, k):
        self.key_at = time.time()
        return self.send(k)

    def line(self, text):
        time.sleep(max(0.0, self.key_at + 1.0 - time.time()))   # a person, not a script: no hotkey
        self.key_at = 0.0
        for ch in text:
            self.sock.send(ch.encode(CODEC[page]))
            time.sleep(0.02)
        return self.send("\r")


    def all_text(self):
        return "".join(self.screen.line(i + 1) for i in range(self.rows))


failures = []


def check(ok, label, detail=""):
    print(("ok   " if ok else "FAIL ") + label + (("\n     " + detail) if not ok and detail else ""))
    if not ok:
        failures.append(label)


def sign_up(c, handle, password):
    c.read()
    # The question comes at the end of the detection window, after a quiet read has already
    # returned: wait for it like any other needle.
    if c.wait("did not say what it draws", 3.0):
        c.send({"utf8": "2", "cp437": "1"}[page])
        c.read()
    c.key("N"); c.wait("Handle")
    c.line(handle); c.wait("Password")
    c.line(password); c.line("Bar Tester"); c.line("Testville")
    c.wait("Press any key")
    c.key("x")
    return c.wait("Main Board Command")


def bar_rows(c):
    """Every row that currently reads like the chat bar, with its number."""
    return [i + 1 for i in range(c.rows) if "NODE CHAT" in c.screen.line(i + 1)]


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    host, port = sys.argv[1], int(sys.argv[2])
    a = Caller(host, port, "SYSOP", rows_want)
    if not sign_up(a, "SYSOP", "barpass1"):
        print("FAIL signup: no main menu for SYSOP")
        return 1
    # BUBBA connects only now: the board asks a line for its screen size in the first seconds of
    # a connection, and a client that sits unread answers it long after the window has closed.
    b = Caller(host, port, "BUBBA", rows_want)
    if not sign_up(b, "BUBBA", "barpass2"):
        print("FAIL signup: no main menu for BUBBA")
        return 1
    for c in (a, b):
        c.key("C")
        c.wait("Q quit", 4.0)

    check(bar_rows(b) == [b.rows], f"the bar is on the last row of a {b.rows}-row screen",
          f"rows found: {bar_rows(b)}\n{b.screen.dump()}")
    check(b.screen.line(b.rows - 1).startswith(">"), "the prompt is the row above it",
          b.screen.dump())
    check(b.screen.region == 0, "the board sent no scroll region (ESC[...r)", f"seen {b.screen.region}")
    check(b.screen.save == 0, "the board saved or restored no cursor (ESC s / ESC u)", f"seen {b.screen.save}")

    # Talk. The bar must not move, and the page must hold together, line after line.
    drift = []
    for n in range(1, 11):
        b.line("chat line %d from bubba" % n)
        time.sleep(0.25)
        a.read(0.3)
        if bar_rows(b) != [b.rows] or bar_rows(a) != [a.rows]:
            drift.append(n)
    a.line("and one back from the sysop")
    time.sleep(0.4)
    b.read(0.4)
    check(not drift, "the bar held through ten lines typed and one answered",
          f"moved on line(s) {drift}\n{b.screen.dump()}")
    check("chat line 10 from bubba" in b.all_text(), "what was typed is on the screen", b.screen.dump())
    check("[BUBBA] chat line 5 from bubba" in b.all_text(),
          "the sender's own line reads like everyone else's", b.screen.dump())
    check("and one back from the sysop" in a.all_text(),
          "the other node sees the answer", a.screen.dump())

    # A line wider than the screen is folded by the board: a row that wrapped on its own would
    # push the bar off exactly as a scroll region would have.
    b.line("wide " + "x" * 200)
    time.sleep(0.4)
    a.read(0.4)
    check(bar_rows(b) == [b.rows] and bar_rows(a) == [a.rows],
          "a line twice as wide as the screen leaves the bar alone",
          f"BUBBA {bar_rows(b)} SYSOP {bar_rows(a)}\n{b.screen.dump()}")

    # /W answers above the prompt, and the bar and the prompt stay where they are.
    b.line("/W")
    time.sleep(0.3)
    check(bar_rows(b) == [b.rows], "/W keeps the page", b.screen.dump())
    check("In chat" in b.all_text(), "/W says who is here", b.screen.dump())

    # Leaving: the whole screen comes back for the one who goes.
    b.line("QUIT")
    time.sleep(0.3)
    a.read(0.4)
    check("Main Board Command" in b.seen, "QUIT leaves chat", b.seen[-300:])
    check(bar_rows(a) == [a.rows], "the bar stays for the one who is left", a.screen.dump())
    a.key("q")
    a.wait("Main Board Command", 3.0)
    check(bar_rows(a) == [], "leaving gives the whole screen back", a.screen.dump())

    for c in (a, b):
        c.sock.close()
    print("FAILURES: %d (rows=%d, page=%s)" % (len(failures), rows_want, page))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
