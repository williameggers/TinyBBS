#pragma once
// Streamed output. Art and viewed files are read from the SD card a chunk at
// a time, so any size works. ANSI files opened with V in a file area are
// released at modem speed (the session's cps: baud= in SYSTEM.INI, or the
// browser's SPEED button), so a tall picture scrolls past while it is drawn.
// Everything else is shown at once.
// Part of the single TinyBBS translation unit: included in order from main.cpp.

// True while a paced file is playing: keys then skip or pause it.
static bool streaming(const Session &s) {
  if (s.reader.playing) return true;
  for (const auto &j : s.jobs) if (j.paced) return true;
  return false;
}
// docs/INTERACTION.md, C1: at these screens a letter acts at once, no ENTER.
// Digits and words still make a line (a number, a typed word) that ENTER ends.
static bool hotkeyState(const Session &s) {
  switch (s.state) {
    case LOGIN_CHOICE: case TERMINAL_ASK: case BULLETIN: case MAIN: case USER_LIST: case MSG_MENU: case MSG_READ: case MSG_VIEW: case MSG_KILL:
    case POST_PRIVATE: case JOIN_CONF: case BULLETIN_LIST: case DOOR_MENU: case ANSI_GALLERY: case FILE_MENU: case FILE_LIST: case SYSOP_MENU: case SYSOP_USER_EDIT: case NOTEBOOK:
    case ONELINER: case ONELINER_KILL:
    case FILE_ASK: case FILE_UPLOAD_WAIT: case CHAT:
    case QUEST_MENU: case QUEST_TAVERN: case QUEST_FIGHT: case QUEST_RESULT: case QUEST_BANK: case QUEST_SHOP:
    case QUEST_DUEL_OFFER: case QUEST_DUEL_WAIT: case QUEST_DUEL: case QUEST_DUEL_RESULT: case DICE_BET:
      return true;
    case QUEST_ASK: return s.askKey != 'C';   // a handle is typed; a tier or an amount is a number
    default: return false;
  }
}
// C6: screens where any key goes on (not only a letter).
static bool anyKeyState(const Session &s) { return s.state == BULLETIN || s.state == MSG_VIEW || s.state == QUEST_RESULT || s.state == QUEST_DUEL_RESULT; }
// Key mode for the browser: 0 = line input, 1 = a file is streaming (keys skip
// or pause it), 2 = the reader (every key goes to the board at once), 3 = a key
// screen: every key goes to the board too, which echoes typed digits (the
// browser does not turn pages on a tap there).
// Chat stays a line in the browser: its draft is local and sent whole, and a lone Q line leaves
// (bbs/chat.h). Only Telnet needs the hotkey there, for a lone Q.
static uint8_t keyMode(const Session &s) { return streaming(s) ? 1 : s.state == READER || s.state == FILE_IMAGE || s.state == FILE_MUSIC ? 2 : hotkeyState(s) && s.state != CHAT ? 3 : 0; }
static bool outputDone(const Session &s) { return s.jobs.empty() && !s.pending.length() && !s.output.length(); }
// When a GOODBYE line may hang up: once its output has gone out. G asks that the drawn screen
// stay up a while (cmd_main.h sets goodbyeHold): the timer starts at the tick the last byte
// left, and the line closes GOODBYE_HOLD_MS later. A SysOp kick holds nothing: it closes the
// moment its line is out. Every transport calls this on every pass.
static bool goodbyeReady(Session &s) {
  if (s.state != GOODBYE || !outputDone(s)) return false;
  if (!s.goodbyeHold) return true;
  if (!s.goodbyeAt) { s.goodbyeAt = millis(); return false; }
  return msSince(millis(), s.goodbyeAt) >= GOODBYE_HOLD_MS;
}

// Append up to `want` bytes of the job's file to `out`. Returns true when the
// file is finished (end, DOS EOF mark 0x1A, or unreadable).
static bool streamChunk(StreamJob &j, String &out, size_t want) {
  File f = SD_MMC.open(j.path, FILE_READ);
  if (!f || f.isDirectory() || !f.seek(j.offset)) return true;
  size_t start = out.length();
  bool done = false;
  // Art chunks only end between escape sequences and whole UTF-8 characters,
  // so a skip or a frame boundary never leaves half a sequence behind.
  while (out.length() - start < want || j.inEsc || j.utfLeft) {
    if (f.position() >= j.end) { done = true; break; }
    int b = f.read();
    if (b < 0 || b == 0x1a) { done = true; break; }
    if (j.art) {
      // Board art is trusted: escapes and control bytes pass through, bare LF becomes CRLF.
      // A picture the SysOp drops on the card may still be the original DOS bytes, so those
      // become UTF-8 here the way archive text does: the filter at the transport boundary
      // turns them back for a CP437 caller. ESC passes through too: it introduces the picture's
      // own sequences, and mapping it through the DOS table would draw an arrow and leave the
      // rest of the sequence as visible text.
      if (!j.utf8 && (b >= 0x80 || (b < 0x20 && b != 0 && b != 7 && b != 8 && b != 9 && b != 10 && b != 13 && b != 27))) {
        appendDosGlyph(out, (uint8_t)b);
        j.column = 0;
        continue;
      }
      if (b == '\n' && j.column != 1) out += '\r';
      out += char(b);
      j.column = b == '\r' ? 1 : 0;
      j.lineStart = b == '\n';
      if (j.utfLeft) j.utfLeft = (b & 0xc0) == 0x80 ? j.utfLeft - 1 : 0;
      else if (b >= 0xc0) j.utfLeft = utf8Tail(b);
      if (b == 27) j.inEsc = 1;
      else if (j.inEsc == 1) j.inEsc = b == '[' ? 2 : 0;
      else if (j.inEsc == 2 && b >= 0x40 && b <= 0x7e) j.inEsc = 0;
      continue;
    }
    // Archive files: only the ANSI drawing subset passes, DOS glyphs become UTF-8.
    if (b == 27) { readArchiveEscape(f, j.end, out, j.ansi); continue; }
    if (b == '\r' || b == '\n') {
      // A bare CR returns to column 1 so art can draw over the same line.
      if (b == '\r' && !(f.position() < j.end && f.peek() == '\n')) { out += '\r'; j.column = 0; continue; }
      if (b == '\r') f.read();
      out += "\r\n";
      j.column = 0;
      continue;
    }
    if (b == '\t') {
      do { out += ' '; ++j.column; } while (j.column < j.width && j.column % 8);
      continue;
    }
    if (j.ansi && b < 32 && b != 0 && b != 7 && b != 8) { appendDosGlyph(out, b); continue; }
    if (b < 32 || b == 127) continue;
    // ANSI art moves the cursor around, so the terminal does the wrapping at
    // column 80, as it did on DOS. Plain text is wrapped here.
    if (!j.ansi && j.column >= j.width) {
      if (j.crop) {  // skip the rest of the line, including UTF-8 tails
        if (j.utf8 && b >= 0xc0) { uint8_t tail = utf8Tail(b); while (tail-- && f.position() < j.end && (f.peek() & 0xc0) == 0x80) f.read(); }
        continue;
      }
      out += "\r\n"; j.column = 0;
    }
    ++j.column;
    if (b < 128) out += char(b);
    else if (!j.utf8) appendDosGlyph(out, b);
    else {
      char glyph[4] = {char(b)};
      uint8_t tail = utf8Tail(b), got = 0;
      while (got < tail && f.position() < j.end && (f.peek() & 0xc0) == 0x80) glyph[++got] = char(f.read());
      if (tail && got == tail && !(uint8_t(glyph[0]) == 0xc2 && uint8_t(glyph[1]) < 0xa0)) out.concat(glyph, got + 1);
      else out += '?';
    }
  }
  j.offset = f.position();
  f.close();
  if (done && j.art && !j.lineStart) out += "\r\n";
  return done;
}

// Never cut inside a UTF-8 character: a WebSocket text frame must be valid UTF-8, and the
// output filter below turns a chunk into whole glyphs or none.
static size_t utf8Cut(const String &s, size_t want) {
  if (want >= s.length()) return s.length();
  size_t cut = want;
  while (cut > 0 && ((uint8_t)s[cut] & 0xc0) == 0x80) cut--;
  if (!cut) cut = min((size_t)s.length(), (size_t)(1 + utf8Tail((uint8_t)s[0])));
  return cut;
}

// ---------- the transport boundary -------------------------------------------------------
// The core writes UTF-8 with ANSI escapes. What leaves the board depends on what the caller's
// terminal was found to speak on connect (net/telnet.h): UTF-8 for the browser and for a line
// that said UTF-8, CP437 for an ANSI-BBS terminal such as SyncTERM, and no escapes at all for
// one that draws nothing. This runs between the paced text and the transport buffer, so every
// screen, streamed picture and reader row goes through it once.
//
// An escape sequence is never cut in half on its way out: the state machine keeps what it was
// partway through when a chunk ended.
static bool eatEscape(Session &s, uint8_t b) {
  if (!s.escIn) {
    if (b != 27) return false;
    s.escIn = 1; s.escLen = 0;
    return true;
  }
  if (s.escIn == 1) { s.escIn = b == '[' ? 2 : (b == '(' || b == ')' || b == '*' || b == '+' ? 3 : 0); return true; }
  if (s.escIn == 3) { s.escIn = 0; return true; }  // ESC ( B: a character-set designation
  if ((b >= 0x40 && b <= 0x7e) || ++s.escLen > 16) s.escIn = 0;  // the final byte, or nonsense
  return true;
}

static void pushOutput(Session &s, const char *text, size_t len) {
  if (s.ansi && s.charset == CHARSET_UTF8) { s.output.concat(text, len); return; }
  for (size_t i = 0; i < len;) {
    uint8_t b = (uint8_t)text[i];
    if (!s.ansi && eatEscape(s, b)) { ++i; continue; }
    uint8_t tail = utf8Tail(b);
    if (!tail) { s.output += char(b); ++i; continue; }
    if (i + tail >= len) { s.output += '?'; ++i; continue; }  // a split glyph should not reach here
    uint16_t cp = b & (tail == 1 ? 0x1f : tail == 2 ? 0x0f : 0x07);
    for (uint8_t k = 1; k <= tail; ++k) cp = (cp << 6) | ((uint8_t)text[i + k] & 0x3f);
    appendTerminalGlyph(cp, s.ansi, s.charset == CHARSET_UTF8, s.output);
    i += tail + 1;
  }
}
static void pushOutput(Session &s, const String &text) { pushOutput(s, text.c_str(), text.length()); }

// Move bytes from pending (and queued files) to the transport buffer. Paced
// files go at the session's speed; everything else goes at once. Called for
// every session on every loop pass.
// The reader's play (core/reader.h) feeds rows into the same pipeline.
static uint32_t readerCount(const Reader &r);
static String readerRow(const Reader &r, uint32_t row);
static void readerStopped(Session &s);
static void pace(Session &s, uint32_t now) {
  uint32_t elapsed = now - s.paceAt;
  s.paceAt = now;
  if (s.paused) return;
  size_t budget;
  bool paced = ((!s.jobs.empty() && s.jobs.front().paced) || (s.jobs.empty() && s.reader.playing)) && s.cps;
  if (!paced) { budget = 4096; s.paceCredit = 0; }
  else {
    s.paceCredit = min<uint32_t>(s.paceCredit + min<uint32_t>(elapsed, 1000) * s.cps, 128000);
    budget = s.paceCredit / 1000;
    if (!budget) return;
  }
  size_t moved = 0;
  while (moved < budget) {
    if (!s.pending.length()) {
      if (s.jobs.empty() && s.reader.playing) {
        Reader &r = s.reader;
        if (r.playRow < readerCount(r)) s.pending += readerRow(r, r.playRow++) + "\r\n";
        else readerStopped(s);  // played to the end: back to paging
        continue;
      }
      if (s.jobs.empty()) break;
      StreamJob &j = s.jobs.front();
      size_t want = min<size_t>(max<size_t>(budget - moved, 256), 2048);
      if (streamChunk(j, s.pending, want)) {
        if (!j.art) s.pending += "\x1b[0m";
        s.pending += j.after;
        s.jobs.erase(s.jobs.begin());
      }
      continue;
    }
    size_t take = utf8Cut(s.pending, budget - moved);
    pushOutput(s, s.pending.c_str(), take);
    s.pending.remove(0, take);
    moved += take;
  }
  if (paced) s.paceCredit -= min<uint32_t>(s.paceCredit, moved * 1000);
}

// A key while a file streams: drop the rest of the file(s), keep what was
// written after them (menus, prompts), and show what is already queued now.
static void skipStream(Session &s) {
  if (s.reader.playing && s.jobs.empty()) { s.pending = ""; s.paused = false; readerStopped(s); return; }
  String tail;
  for (auto &j : s.jobs) tail += "\x1b[0m\r\n" + j.after;
  s.jobs.clear();
  s.paused = false;
  pushOutput(s, s.pending);   // the caller skipped a file: what was queued goes out now
  s.pending = tail;
}

// Queue a board art file. Text written after this call appears after the art.
static void art(Session &s, const char *path, const String &fallback = "") {
  if (sdReady && s.ansi) {
    File f = SD_MMC.open(path, FILE_READ);
    if (f && !f.isDirectory() && f.size()) {
      StreamJob j;
      j.path = path;
      j.end = f.size();
      j.art = true;
      // The card is DOS material (tools/check-ansi-encoding.py keeps it CP437): its high bytes
      // become UTF-8 as the file streams. A picture a SysOp saves as UTF-8 passes through untouched.
      uint8_t head[320];
      int got = f.read(head, sizeof(head));
      j.utf8 = got > 0 ? sampleUtf8(head, (size_t)got) : true;
      f.close();
      s.jobs.push_back(j);
      return;
    }
  }
  say(s, fallback);
}
