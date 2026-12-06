#pragma once

// Archive ANSI uses DOS code page 437. The core speaks UTF-8 internally, and a
// line is turned back into CP437 at the transport boundary when the caller's
// terminal says that is what it draws (net/telnet.h, docs/SPEC_1.0.md 6).
static constexpr uint16_t kCp437[] = {
  0x00c7,0x00fc,0x00e9,0x00e2,0x00e4,0x00e0,0x00e5,0x00e7,
  0x00ea,0x00eb,0x00e8,0x00ef,0x00ee,0x00ec,0x00c4,0x00c5,
  0x00c9,0x00e6,0x00c6,0x00f4,0x00f6,0x00f2,0x00fb,0x00f9,
  0x00ff,0x00d6,0x00dc,0x00a2,0x00a3,0x00a5,0x20a7,0x0192,
  0x00e1,0x00ed,0x00f3,0x00fa,0x00f1,0x00d1,0x00aa,0x00ba,
  0x00bf,0x2310,0x00ac,0x00bd,0x00bc,0x00a1,0x00ab,0x00bb,
  0x2591,0x2592,0x2593,0x2502,0x2524,0x2561,0x2562,0x2556,
  0x2555,0x2563,0x2551,0x2557,0x255d,0x255c,0x255b,0x2510,
  0x2514,0x2534,0x252c,0x251c,0x2500,0x253c,0x255e,0x255f,
  0x255a,0x2554,0x2569,0x2566,0x2560,0x2550,0x256c,0x2567,
  0x2568,0x2564,0x2565,0x2559,0x2558,0x2552,0x2553,0x256b,
  0x256a,0x2518,0x250c,0x2588,0x2584,0x258c,0x2590,0x2580,
  0x03b1,0x00df,0x0393,0x03c0,0x03a3,0x03c3,0x00b5,0x03c4,
  0x03a6,0x0398,0x03a9,0x03b4,0x221e,0x03c6,0x03b5,0x2229,
  0x2261,0x00b1,0x2265,0x2264,0x2320,0x2321,0x00f7,0x2248,
  0x00b0,0x2219,0x00b7,0x221a,0x207f,0x00b2,0x25a0,0x00a0
};

// Bytes 1-31 were glyphs too on a DOS screen: smileys, card suits, arrows.
static constexpr uint16_t kCp437Low[] = {
  0x0020,0x263a,0x263b,0x2665,0x2666,0x2663,0x2660,0x2022,
  0x25d8,0x25cb,0x25d9,0x2642,0x2640,0x266a,0x266b,0x263c,
  0x25ba,0x25c4,0x2195,0x203c,0x00b6,0x00a7,0x25ac,0x21a8,
  0x2191,0x2193,0x2192,0x2190,0x221f,0x2194,0x25b2,0x25bc
};
static void appendDosGlyph(String &out, uint8_t byte) {
  const uint16_t cp = byte < 0x20 ? kCp437Low[byte] : kCp437[byte - 0x80];
  if (cp < 0x800) out += char(0xc0 | (cp >> 6));
  else {
    out += char(0xe0 | (cp >> 12));
    out += char(0x80 | ((cp >> 6) & 63));
  }
  out += char(0x80 | (cp & 63));
}

static uint8_t utf8Tail(uint8_t byte) {
  if (byte >= 0xc2 && byte <= 0xdf) return 1;
  if (byte >= 0xe0 && byte <= 0xef) return 2;
  if (byte >= 0xf0 && byte <= 0xf4) return 3;
  return 0;
}

static bool sampleUtf8(const uint8_t *bytes, size_t len) {
  bool nonAscii = false;
  for (size_t i = 0; i < len;) {
    uint8_t first = bytes[i++];
    if (first < 0x80) continue;
    uint8_t tail = utf8Tail(first);
    if (!tail) return false;
    if (i + tail > len) return nonAscii;
    if ((first == 0xe0 && bytes[i] < 0xa0) || (first == 0xed && bytes[i] >= 0xa0) ||
        (first == 0xf0 && bytes[i] < 0x90) || (first == 0xf4 && bytes[i] >= 0x90)) return false;
    while (tail--) if ((bytes[i++] & 0xc0) != 0x80) return false;
    nonAscii = true;
  }
  return nonAscii;
}

// Only the bounded ANSI drawing subset crosses the terminal boundary.
// In particular, file contents cannot emit OSC download links or clipboard commands.
static void readArchiveEscape(File &file, uint32_t end, String &out, bool ansi) {
  if (file.position() >= end) return;
  int kind = file.peek();
  if (kind == ']' || kind == 'P' || kind == '_' || kind == '^' || kind == 'X') {
    file.read();
    int previous = 0;
    while (file.position() < end) {
      int next = file.read();
      if (next < 0 || next == 7 || (previous == 27 && next == '\\')) break;
      previous = next;
    }
    return;
  }
  if (kind != '[') return;
  file.read();
  char params[25];
  size_t size = 0;
  bool valid = true;
  while (file.position() < end) {
    int next = file.read();
    if (next < 0 || next == 27) return;
    if (next >= '@' && next <= '~') {
      if (!ansi || !valid || !strchr("mABCDHfGJKsu", next)) return;
      if (next != 'm') {
        // Avoid expensive movement in old terminal emulators.
        unsigned value = 0;
        for (size_t i = 0; i < size; ++i) {
          value = params[i] == ';' ? 0 : value * 10 + (params[i] - '0');
          if (value > 999) return;  // ESC[255D (to column 1) is common in art
        }
      }
      out += "\x1b[";
      out.concat(params, size);
      out += char(next);
      return;
    }
    if (size < sizeof(params) && ((next >= '0' && next <= '9') || next == ';'))
      params[size++] = char(next);
    else valid = false;
  }
}

// ---------- UTF-8 back to what a DOS screen showed ---------------------------------------
// appendCodepoint lives here rather than in core/reader.h: the code page and the way a code
// point is written belong together, and the transport boundary below needs both.
static void appendCodepoint(String &out, uint16_t cp) {
  if (cp < 0x80) out += char(cp);
  else if (cp < 0x800) { out += char(0xc0 | (cp >> 6)); out += char(0x80 | (cp & 63)); }
  else { out += char(0xe0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 63)); out += char(0x80 | (cp & 63)); }
}

// The CP437 byte for a code point, 0 when the DOS set has no code for it. The reverse of the
// two tables above is a scan over 159 entries; it runs once per drawn character of one
// caller's output, on art that uses a handful of glyphs. If a trace ever shows it, the next
// step is a boot-built index, not a cleverer loop.
static uint8_t cp437Of(uint16_t cp) {
  if (cp < 0x80) return (uint8_t)cp;
  for (uint8_t i = 0; i < 128; ++i) if (kCp437[i] == cp) return 0x80 + i;
  for (uint8_t i = 1; i < 32; ++i) if (kCp437Low[i] == cp) return i;  // ☺ ♥ ↔ ▲: the glyphs below 0x20
  return 0;
}

// The nearest CP437 byte for a glyph the DOS set never had: the heavier and mixed box lines,
// the quarter blocks, the rounded corners, and the punctuation a modern text file carries.
// Board art needs the first group: MAIN.ANS draws with ╼ and ╾.
static uint8_t cp437Near(uint16_t cp) {
  if (cp >= 0x2504 && cp <= 0x250B) return (cp & 1) ? 0xb3 : 0xc4;  // dashed lines
  if (cp >= 0x254C && cp <= 0x254F) return (cp & 1) ? 0xb2 : 0xcd;  // dashed double lines
  if (cp >= 0x256D && cp <= 0x2570) return (uint8_t[]){0xda, 0xbf, 0xd0, 0xd9}[cp - 0x256D];  // ╭╮╰╯
  if (cp >= 0x2571 && cp <= 0x2573) return (uint8_t[]){'/', '\\', '+'}[cp - 0x2571];          // diagonals
  if (cp >= 0x2574 && cp <= 0x257F) {
    // Even code points are horizontal, odd ones vertical; the heavy half of the range draws
    // as the double line, the light half as the single one.
    bool heavy = (cp >= 0x2578 && cp <= 0x257B) || cp >= 0x257E;
    return (cp & 1) ? (heavy ? 0xb2 : 0xb3) : (heavy ? 0xcd : 0xc4);
  }
  if (cp >= 0x2581 && cp <= 0x2587) return cp >= 0x2585 ? 0xdc : 0x20;  // ▁▂▃ empty, ▅▆▇ ▄
  if (cp >= 0x2589 && cp <= 0x258F) return 0xdb;                        // ▉▊▋▌▍▎▏: nearly full
  if (cp == 0x2594) return 0xdf;                                        // ▔ -> ▀
  if (cp == 0x2595) return 0xde;                                        // ▕ -> ▐
  if (cp >= 0x2596 && cp <= 0x259F) return 0xdb;                        // the quadrant blocks
  switch (cp) {
    case 0x00a0: return ' ';       // a non-breaking space is still a space
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015:
      return 0xc4;                 // a dash in a quoted Fido line draws as the box line
    case 0x2018: case 0x2019: case 0x201a: case 0x201b: return '\'';
    case 0x201c: case 0x201d: case 0x201e: case 0x201f: return '"';
    case 0x2026: return '.';        // an ellipsis gets one byte; the screen has no three dots
    case 0x2039: case 0x00ab: return '<';
    case 0x203a: case 0x00bb: return '>';
    case 0x2122: return 'M';        // ™ in a file description
    case 0x2022: return 0x07;       // • (kCp437Low already maps it: restated for the caller below)
    default: return 0;
  }
}

// A terminal that draws nothing at all gets the plain-ASCII shape, the way a board printed a
// picture into its .ASC twin: frames become lines, blocks become fill.
static char asciiNear(uint16_t cp) {
  if (cp >= 0x2500 && cp <= 0x250b) return (cp & 1) ? '|' : '-';
  if (cp >= 0x250c && cp <= 0x257f) {
    if (cp >= 0x256d && cp <= 0x2573) return (cp & 1) ? '/' : '+';  // corners and diagonals
    return '+';  // the box set: every one of them is a corner or a junction of two lines
  }
  if (cp >= 0x2580 && cp <= 0x259f) {
    if (cp == 0x2591) return '.';
    if (cp == 0x2592) return ':';
    if (cp == 0x2593) return '*';
    return '#';
  }
  if (cp >= 0x00c0 && cp <= 0x00ff) {  // an accented name still reads: Rönnberg -> Ronnberg
    static const char upper[] = "AAAAAAA" "C" "EEEE" "IIII" "D" "N" "OOOOO" "x" "O" "UUUU" "Y" "T" "s";
    static const char lower[] = "aaaaaaa" "c" "eeee" "iiii" "d" "n" "ooooo" "/" "o" "uuuu" "y" "t" "y";
    return (cp < 0xe0 ? upper : lower)[cp & 0x1f];
  }
  if (cp == 0x2026) return '.';
  if (cp >= 0x2010 && cp <= 0x2015) return '-';
  if (cp == 0x2018 || cp == 0x2019 || cp == 0x201a || cp == 0x201b) return '\'';
  if (cp == 0x201c || cp == 0x201d || cp == 0x201e || cp == 0x201f) return '"';
  if (cp >= 0x25a0 && cp <= 0x25ff) return '#';
  if (cp == 0x00a0) return ' ';
  return 0;
}

// One code point, the way this caller's terminal wants it: UTF-8 for the browser and for a
// line that said UTF-8, one CP437 byte for an ANSI-BBS terminal, plain ASCII otherwise.
static void appendTerminalGlyph(uint16_t cp, bool ansi, bool utf8, String &out) {
  if (ansi && utf8) { appendCodepoint(out, cp); return; }
  if (!ansi) {
    char plain = asciiNear(cp);
    if (plain) { out += plain; return; }
    out += (cp >= 0x20 && cp <= 0x7e) ? char(cp) : '?';
    return;
  }
  uint8_t byte = cp437Of(cp);
  if (!byte) byte = cp437Near(cp);
  out += byte ? char(byte) : '?';
}
