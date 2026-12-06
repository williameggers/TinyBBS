#!/usr/bin/env python3
"""Seed the one-liner wall so a new board looks inhabited on the first call.

Writes sd/BBS/DATA/MSGS/ONELINERS.DAT (git-ignored, like all generated card
data): the last ten lines callers "left", oldest first, in the format the
board uses:

    id|1997-03-12 23:41|HANDLE|The line itself.

Handles are invented, in the spirit of tools/fidonet-seed.py. Every line is
at most 73 characters, the board's wall width (2 indent + 2 number + 2
spaces + text = 79 columns). The records carry no % or | characters, which
the board would store escaped; the dates are spread over the week before the
SYSTEM.INI epoch, so the wall looks weeks old, not made tonight.

The board reads the file at boot and on the SysOp RELOAD. A new line posted
by a caller pushes the oldest seeded one off, as designed: the seed ages
out by itself.

Usage:  python tools/seed-oneliners.py [--out sd/BBS/DATA/MSGS/ONELINERS.DAT]
"""
import argparse
import os

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_OUT = os.path.join(HERE, '..', 'sd', 'BBS', 'DATA', 'MSGS', 'ONELINERS.DAT')

# (date, handle, line): ten believable one-liners from a board in March 1997.
LINES = [
    ('1997-03-08 01:12', 'PhreakRick', '14.4k forever. 28.8 when the line is clean and the moon is right.'),
    ('1997-03-09 20:47', 'ANSiQueen', 'who replaced the menu art with something boring? bring back the flames'),
    ('1997-03-10 03:26', 'ByteMe', '3am again. the coffee is bad and the modem lights are beautiful.'),
    ('1997-03-10 19:03', 'SysOpFriend', 'nice boards don\'t die, they just stop answering the phone.'),
    ('1997-03-11 10:58', 'ModemMarty', 'anyone else hear the new USRobotics handshake? sounds like hope.'),
    ('1997-03-11 23:31', 'Gh0stWalker', 'read the legend door twice. tell the guy in kouvola i said hi.'),
    ('1997-03-12 07:44', 'TerminalTia', 'if your ANSI looks wrong you are out of .NFO and out of patience.'),
    ('1997-03-12 22:15', 'CrashDummy', 'uploaded 4 files, got 3 downloads back. the ratio gods are kind.'),
    ('1997-03-13 16:20', 'NeonLurker', 'been reading for two weeks. today i finally posted. hi.'),
    ('1997-03-13 23:58', 'FloppyDave', 'found my old door games disk in a shoebox. the year is 1997, right?'),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=DEFAULT_OUT)
    args = ap.parse_args()
    rows = []
    for n, (date, handle, text) in enumerate(LINES, start=1):
        assert len(text) <= 73, f'too long: {text}'
        assert len(handle) <= 16, f'handle too long: {handle}'
        assert '%' not in text and '|' not in text, f'needs escaping: {text}'
        rows.append(f'{n}|{date}|{handle}|{text}')
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, 'w', newline='\r\n') as w:
        w.write('\n'.join(rows) + '\n')
    print(f'{len(rows)} one-liners -> {args.out}')


if __name__ == '__main__':
    main()
