#!/usr/bin/env python3
"""Check that the card's ANSI art is CP437, not UTF-8.

The board speaks UTF-8 inside and detects either code page when it reads a
file (sampleUtf8 in src/bbs/cp437.h), so a UTF-8-saved picture still draws
today. But art on the card is DOS material: original archives, FILE_ID.DIZ
text and anything a SysOp edits byte for byte in the SysOp file page are
CP437, and the same bytes on a UTF-8 misdetecting file come out as boxes.
Keep the source of truth CP437 and let the board convert.

A file fails when it decodes as UTF-8 and contains non-ASCII characters:
the box and shade glyphs were saved in the wrong code page. Pure ASCII is
valid CP437 and passes. The unmappable ╼ ╾ draw as ─ ═ (cp437Near in the
firmware); convert them the same way before re-saving.

Fix a file with (line endings and escape sequences untouched):

    python3 -c "p='FILE.ANS'; s=open(p,encoding='utf-8').read().replace(chr(0x257c),chr(0x2500)).replace(chr(0x257e),chr(0x2550)); open(p,'w',encoding='cp437',newline='').write(s)"

Usage:  python3 tools/check-ansi-encoding.py [--root sd/BBS]
"""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
EXTENSIONS = ('.ans', '.asc')


def check(path):
    """Return None when the file is fine, else a one-line reason."""
    with open(path, 'rb') as f:
        raw = f.read()
    if all(b < 0x80 for b in raw):
        return None  # ASCII is CP437
    try:
        text = raw.decode('utf-8')
    except UnicodeDecodeError:
        return None  # not valid UTF-8: the high bytes are the DOS page
    non_ascii = [ch for ch in text if ord(ch) > 0x7f]
    if not non_ascii:
        return None
    first = min(non_ascii, key=ord)
    return (f'UTF-8: {len(non_ascii)} non-ASCII characters, e.g. U+{ord(first):04X}; '
            're-save as CP437')


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--root', default=os.path.join(HERE, '..', 'sd', 'BBS'),
                    help='folder to scan (default: sd/BBS)')
    args = ap.parse_args()

    checked, bad = 0, []
    for folder, _dirs, files in os.walk(args.root):
        for name in sorted(files):
            if not name.lower().endswith(EXTENSIONS):
                continue
            path = os.path.join(folder, name)
            checked += 1
            reason = check(path)
            if reason:
                bad.append(f'{os.path.relpath(path, os.path.join(HERE, ".."))}: {reason}')

    for line in bad:
        print('FAIL ' + line)
    print(f'{checked - len(bad)}/{checked} art files are CP437')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
