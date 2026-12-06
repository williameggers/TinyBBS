#pragma once
// Telnet listener, IAC filtering and terminal detection.
// Part of the single TinyBBS translation unit: included in order from main.cpp.
//
// A caller's terminal says what it speaks before the board draws anything for it
// (docs/SPEC_1.0.md 6 "detect/ask ANSI", and the TERMINAL_DETECT state in 31). Four ways, in
// the order they are answered:
//   - the code page it names in a CHARSET subnegotiation (RFC 2066);
//   - the terminal type it names in a TERMINAL-TYPE subnegotiation (RFC 1091);
//   - whether it answers a cursor position report at all, which is what doors have always
//     used to tell an ANSI emulator from a typewriter;
//   - where the cursor stands after the board writes a UTF-8 byte order mark: a UTF-8 screen
//     folds the three bytes into one zero-width glyph and the cursor stays in the column it
//     was returned to; a DOS screen draws three glyphs and it moves three.
// What was found sets `charset` and `ansi` on the session; core/stream.h turns the board's
// UTF-8 into those bytes on the way out. SyncTERM and every other ANSI-BBS terminal gets the
// DOS code page, which is the classic default and what the pictures were drawn for.

WiFiServer telnet(23);

// Telnet commands (RFC 854) and the two options the board listens for.
static constexpr uint8_t tnIAC = 255, tnSE = 240, tnSB = 250, tnWILL = 251, tnWONT = 252, tnDO = 253, tnDONT = 254;
static constexpr uint8_t tnEcho = 1, tnSga = 3, tnTty = 24, tnCharset = 42;
// CHARSET subnegotiation commands (RFC 2066), and TERMINAL-TYPE's IS and SEND.
static constexpr uint8_t csRequest = 1, csAccepted = 2, csRejected = 3, ttySend = 1, ttyIs = 0;
// How long a line may take to answer. A client that says nothing gets the first screen after
// the short window; one that has started a CHARSET subnegotiation gets the longer one, because
// a charset answer comes after the board's request for it, one round trip later.
static constexpr uint32_t DETECT_MS = 800;
static constexpr uint32_t DETECT_ASKED_MS = 2500;

// bbs/board.h: the window closed, so draw the first screen (or ask, if nothing was learned), and
// the same when an answer arrives after the window.
static void detectAnswer(Session &s);
static void terminalLearned(Session &s);

// A name from a subnegotiation, upper case and without the punctuation, so "UTF-8", "utf8" and
// "UTF8-1" are one thing and "CP437", "IBM437" and "437" are another.
static size_t flatName(const char *text, size_t len, char *out, size_t cap) {
  size_t n = 0;
  for (size_t i = 0; i < len && n + 1 < cap; ++i) {
    char c = text[i];
    if (c < ' ' || c == 127) break;  // the end of the name
    if (c == '-' || c == '_' || c == '.') continue;
    if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    out[n++] = c;
  }
  out[n] = 0;
  return n;
}
// A code page name: 1 = UTF-8, 2 = the DOS page, 0 = something the board does not draw.
static uint8_t nameCharset(const char *name) {
  if (strstr(name, "UTF8") || strstr(name, "UNICODE")) return 1;
  if (strstr(name, "437") || strstr(name, "IBMPC") || strstr(name, "ANSI")) return 2;
  return 0;
}
// A terminal type says almost nothing about the code page: SyncTERM picks the name from its
// screen mode and the code page from its font, so "xterm-256color" can perfectly well be a
// CP437 terminal. Only the clearly DOS and BBS names are read as the IBM page (which also ends
// the wait early, because it tells us the line is a BBS terminal). Nothing here ever concludes
// UTF-8: that comes from an RFC 2066 charset, the mark probe below (the caller's screen proves it,
// empirically), the caller's own answer, the account flag, or SYSTEM.INI.
static int8_t typeCharset(const char *name) {
  if (strstr(name, "437") || strstr(name, "ANSI") || strstr(name, "DOS") || strstr(name, "BBS") ||
      strstr(name, "CTERM") || strstr(name, "SYNCTERM") || strstr(name, "ANSWR") || strstr(name, "TELIX"))
    return 2;
  return -1;  // the name tells us nothing about the page
}
static bool typeIsPlain(const char *name) {
  // A terminal type that has no drawing at all. "TTY" is matched exactly: PuTTY ends in it.
  return strstr(name, "DUMB") || !strcmp(name, "TTY") || !strcmp(name, "IP") || strstr(name, "VT52");
}

// RFC 1091: IAC SB 24 <IS|SEND> <name...> IAC SE.
static void telnetTerminalType(Session &s, const char *payload, size_t len) {
  if (!len || (uint8_t)payload[0] != ttyIs) return;  // only the client names a terminal
  char name[24];
  flatName(payload + 1, len - 1, name, sizeof(name));
  if (!*name) return;
  s.terminal = name;
  int8_t byType = typeCharset(name);
  if (byType >= 0) { s.charset = byType == 1 ? CHARSET_UTF8 : CHARSET_CP437; s.charsetSaid = true; }
  if (typeIsPlain(name)) s.ansi = false;
  terminalLearned(s);   // a line that answered after its window closed still gets the right screen
}

// RFC 2066: IAC SB 42 <command> <charsets...> IAC SE. A REQUEST lists what the sender can use,
// separated by the first octet of the list; an ACCEPTED names what is now in force.
static void telnetCharset(Session &s, const char *payload, size_t len) {
  if (!len) return;
  uint8_t command = (uint8_t)payload[0];
  if (command == csRejected) return;
  const char *list = payload + 1;
  size_t size = len - 1;
  char sep = ' ';
  if (command == csRequest && size && !(list[0] >= 'A' && list[0] <= 'Z') && !(list[0] >= 'a' && list[0] <= 'z') &&
      !(list[0] >= '0' && list[0] <= '9')) { sep = list[0]; ++list; --size; }  // the separator octet
  for (size_t at = 0; at < size;) {
    size_t end = at;
    while (end < size && list[end] != sep) ++end;
    char name[24];
    flatName(list + at, end - at, name, sizeof(name));
    at = end + 1;
    uint8_t which = nameCharset(name);
    if (!which) continue;  // a set the board does not draw: try the sender's next preference
    s.charset = which == 1 ? CHARSET_UTF8 : CHARSET_CP437;
    s.charsetSaid = true;
    terminalLearned(s);   // as above: the answer may come after the board gave up waiting
    if (!s.terminal.length()) s.terminal = name;  // a charset name is still the best label we have
    if (command == csRequest) {  // say which one is in force, then use it both ways
      char reply[32];
      size_t n = 0;
      reply[n++] = char(tnIAC); reply[n++] = char(tnSB); reply[n++] = char(tnCharset); reply[n++] = char(csAccepted);
      for (size_t i = 0; name[i] && n < sizeof(reply) - 2; ++i) reply[n++] = name[i];
      reply[n++] = char(tnIAC); reply[n++] = char(tnSE);
      s.socket.write((const uint8_t *)reply, n);
    }
    return;
  }
}

static void telnetSubnegotiated(Session &s) {
  if (s.sbLen > 1) {
    if (s.sbOpt == tnTty) telnetTerminalType(s, s.sb + 1, s.sbLen - 1);
    else if (s.sbOpt == tnCharset) telnetCharset(s, s.sb + 1, s.sbLen - 1);
  }
  s.sbLen = 0; s.sbOpt = 0;
}

static void telnetSend(Session &s, const uint8_t *bytes, size_t len) { s.socket.write(bytes, len); }

static void telnetNegotiate(Session &s, uint8_t command, uint8_t option) {
  // The board needs no option to draw a screen except these two, and refuses the rest as before.
  if (option == tnCharset || option == tnTty) {
    if (option == tnCharset && command == tnWILL) {
      static const uint8_t doCharset[] = {tnIAC, tnDO, tnCharset};
      telnetSend(s, doCharset, sizeof(doCharset));
      if (!s.charsetAsked) {  // "either page works: pick one", so a UTF-8 terminal says so
        static const uint8_t ask[] = {tnIAC, tnSB, tnCharset, csRequest, ' ', 'C', 'P', '4', '3', '7', ' ',
                                      'U', 'T', 'F', '-', '8', tnIAC, tnSE};
        s.charsetAsked = true;
        telnetSend(s, ask, sizeof(ask));
      }
    }
    if (option == tnTty && command == tnWILL) {
      static const uint8_t askType[] = {tnIAC, tnDO, tnTty, tnIAC, tnSB, tnTty, ttySend, tnIAC, tnSE};
      telnetSend(s, askType, sizeof(askType));
    }
    return;
  }
  if (command == tnWILL || (command == tnDO && option != tnEcho && option != tnSga)) {
    const uint8_t response[] = {tnIAC, uint8_t(command == tnWILL ? tnWONT : tnDONT), option};
    telnetSend(s, response, sizeof(response));
  }
}

// The probe's answer arrives when it likes: a terminal that named itself first (which ends the
// window at once) reports its cursor a moment later. Those bytes are not keys - left to the line
// editor they type "[24;80R" onto the screen. The sequence is swallowed while it matches a report
// and handed back whole when it is something else, because a cursor key is real input.
static constexpr uint32_t PROBE_GRACE_MS = 4000;
static void telnetFeed(Session &s, const String &bytes, bool duringWindow) {
  if (duringWindow) { if (s.detectKeys.length() < 24) s.detectKeys += bytes; return; }
  input(s, bytes);
}
// "ESC[<row>;<col>R" -> what the caller's screen is and what it draws. The board parks the cursor
// in the bottom right corner before it asks (see the probe in tickTelnet), so the row and column
// it gets back first are the screen's height and width, and a fixed bar can go on the caller's
// own last row. A report that is not a size at all leaves the board's own 24x80 model alone.
// The second report answers the byte order mark written right after a CR: still in column one,
// the three bytes were folded into one zero-width glyph and the page is UTF-8; further right,
// they drew as glyphs and nothing is concluded, so the window ends with the terminal question.
static void telnetProbeReport(Session &s, const String &report) {
  String digits[2];
  int which = 0;
  for (size_t i = 0; i < report.length() && which < 2; ++i) {
    char c = report[i];
    if (c >= '0' && c <= '9') digits[which] += c;
    else if (c == ';' && digits[which].length()) ++which;
  }
  long rows = digits[0].toInt(), cols = digits[1].toInt();
  if (++s.probeReports > 2) return;
  if (s.probeReports == 1) {
    setScreenSize(s, rows, cols);
    trace("SCREEN_SIZE", String("node ") + s.node + " " + s.screenRows + "x" + s.screenCols);
    return;
  }
  if (cols != 1 || s.charsetSaid) return;  // the mark drew, or the line already named its page
  if (!s.detecting && s.state != TERMINAL_ASK) return;  // the session has settled without the answer
  s.charset = CHARSET_UTF8;
  s.charsetSaid = true;
  if (s.terminal == "probe") s.terminal = "probe utf8";
  trace("TERM_PROBE", String("node ") + s.node + " zero-width mark: utf8");
  terminalLearned(s);
}
// True when the byte belongs to an escape sequence the board asked the terminal about.
static bool telnetProbeByte(Session &s, uint8_t b, bool duringWindow) {
  if (!s.probeIn) {
    if (b != 27) return false;  // an ordinary key
    s.probeIn = 1; s.probeBuf = "\x1b";
    return true;
  }
  if (s.probeBuf.length() > 12) { s.probeIn = 0; s.probeBuf = ""; }  // not a report we recognise
  else s.probeBuf += char((char)b);
  if (s.probeIn == 1) {
    if (b != '[' && b != 'O') {  // ESC and one more byte: the pair is not a report
      String pair = s.probeBuf;
      s.probeIn = 0; s.probeBuf = "";
      telnetFeed(s, pair, duringWindow);
      return true;
    }
    s.probeIn = 2;
    return true;
  }
  if ((b >= '0' && b <= '9') || b == ';' || b == '?') return true;  // still parameters
  String seq = s.probeBuf;
  s.probeIn = 0; s.probeBuf = "";
  if (b == 'R' || b == 'c') {  // the cursor position report, or a device attributes reply
    s.ansi = true;
    if (!s.terminal.length()) s.terminal = "probe";
    if (b == 'R') telnetProbeReport(s, seq);   // probeBuf is already cleared at this point
    return true;
  }
  telnetFeed(s, seq, duringWindow);  // a cursor key: the reader wants it whole
  return true;
}

// One key, not one byte: the DOS page's high bytes are glyphs, and a UTF-8 key arrives in
// pieces the line editor must see whole so a backspace cannot leave half of it in the text.
static void telnetKey(Session &s, uint8_t byte) {
  if (s.charset == CHARSET_CP437) {
    String key;
    if (byte >= 0x80) appendDosGlyph(key, byte);  // the glyph, as UTF-8: that is what a record holds
    else key = char((char)byte);
    input(s, key);
    return;
  }
  if (s.inLeft) {
    if (s.inLen < sizeof(s.inChar) - 1) s.inChar[s.inLen++] = char(byte);
    if (--s.inLeft == 0) {
      s.inChar[s.inLen] = 0;
      String key(s.inChar);
      s.inLen = 0;
      input(s, key);
    }
    return;
  }
  uint8_t tail = utf8Tail(byte);
  if (!tail) { input(s, String(char((char)byte))); return; }
  s.inChar[0] = char(byte); s.inLen = 1; s.inLeft = tail;  // the tails come in the next ticks
}

static void telnetInput(Session &s, uint8_t byte) {
  switch (s.telnetState) {
    case 0:
      if (byte == tnIAC) { s.telnetState = tnIAC; break; }
      if (s.detecting || msSince(millis(), s.detectAt) < PROBE_GRACE_MS) {
        if (telnetProbeByte(s, byte, s.detecting)) break;
      }
      if (s.detecting) {  // typed before there was a screen: held for the screen that follows
        if (s.detectKeys.length() < 24) {
          String key;
          if (s.charset == CHARSET_CP437 && byte >= 0x80) appendDosGlyph(key, byte);
          else key = char((char)byte);
          s.detectKeys += key;
        }
        break;
      }
      telnetKey(s, byte);
      break;
    case tnIAC:
      if (byte == tnIAC) { if (!s.detecting) telnetKey(s, byte); s.telnetState = 0; break; }  // IAC IAC is a data 255
      s.telnetState = (byte >= tnSB && byte <= tnDONT) ? byte : 0;
      break;
    case tnSB:
      if (!s.sbLen) { s.sbOpt = byte; s.sb[s.sbLen++] = char(byte); break; }  // the option code
      if (byte == tnIAC) { s.telnetState = tnSE; break; }
      if (s.sbLen < sizeof(s.sb)) s.sb[s.sbLen++] = char(byte);  // longer than a name tells us nothing
      break;
    case tnSE:
      if (byte == tnSE) { s.telnetState = 0; telnetSubnegotiated(s); }
      else if (byte == tnIAC) { if (s.sbLen < sizeof(s.sb)) s.sb[s.sbLen++] = char(tnIAC); }  // a quoted 255
      else {  // not the end after all: both bytes were data
        if (s.sbLen < sizeof(s.sb)) s.sb[s.sbLen++] = char(tnIAC);
        if (s.sbLen < sizeof(s.sb)) s.sb[s.sbLen++] = char(byte);
        s.telnetState = tnSB;
      }
      break;
    default: {  // WILL, WONT, DO, DONT: one option byte, then back to text
      uint8_t command = s.telnetState;
      s.telnetState = 0;
      telnetNegotiate(s, command, byte);
      break;
    }
  }
}

static void tickTelnet() {
  WiFiClient incoming = telnet.accept();
  if (incoming) {
    Session *slot = allocate(false, incoming);
    if (!slot) { incoming.print("All BBS nodes are busy.\r\n"); incoming.stop(); return; }
    Session &s = *slot;
    // No local echo from the caller, and no go-aheads: that is all a screen needs. In the
    // default setting the line then gets asked what it speaks (bbs/board.h starts the window);
    // a pinned SYSTEM.INI setting skips the asking, so nothing extra goes out at all.
    static const uint8_t hello[] = {tnIAC, tnWILL, tnEcho, tnIAC, tnWILL, tnSga};
    if (!s.detecting) { s.socket.write(hello, sizeof(hello)); }
    else {
      static const uint8_t ask[] = {tnIAC, tnDO, tnTty, tnIAC, tnSB, tnTty, ttySend, tnIAC, tnSE,
                                    tnIAC, tnWILL, tnCharset, tnIAC, tnDO, tnCharset};
      s.socket.write(hello, sizeof(hello));
      s.socket.write(ask, sizeof(ask));
      // The probe, out raw: the transport filter would take the UTF-8 mark through the session's
      // unproven CP437 default and send it as a question mark. The cursor goes to the bottom
      // right corner first so a terminal that does draw escapes never shows it, and the first
      // report says the size of the screen. After it the line returns to column one and writes
      // a byte order mark, which only a UTF-8 screen draws with no width at all; the second
      // report's column tells the two apart (telnetProbeReport).
      static const uint8_t probe[] = {0x1b, '[', '9', '9', '9', ';', '9', '9', '9', 'H',
                                      0x1b, '[', '6', 'n', 0x1b, '[', 'u', '\r',
                                      0xef, 0xbb, 0xbf, 0x1b, '[', '6', 'n'};
      telnetSend(s, probe, sizeof(probe));
    }
  }
  for (auto &s : sessions) if (s.used && !s.web) {
    if (!s.socket.connected()) { closeSession(s); continue; }
    for (size_t budget = 256; budget && s.used && s.socket.available() && s.state != GOODBYE; --budget)
      telnetInput(s, s.socket.read());
    if (!s.used) continue;
    // P49: a full send buffer takes part of the output; the rest waits for the next tick instead of being lost.
    if (s.output.length() && (s.output.length() >= 512 || msSince(millis(), s.sentAt) >= 40)) {
      size_t sent = s.socket.print(s.output);
      s.output = sent >= s.output.length() ? String() : s.output.substring(sent);
      s.sentAt = millis();
    }
    // The window is over: draw the first screen in what the terminal turned out to speak.
    if (s.detecting && (s.charsetSaid || msSince(millis(), s.detectAt) >= (s.charsetAsked ? DETECT_ASKED_MS : DETECT_MS)))
      detectAnswer(s);
    if (s.state == GOODBYE && outputDone(s)) closeSession(s);
  }
}
