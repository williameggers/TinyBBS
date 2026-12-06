#pragma once
// Line input and the top-level command dispatch.
// Part of the single TinyBBS translation unit: included in order from main.cpp.

static void handleLine(Session &s, String line) {
  s.lastAt = millis(); line.trim(); String cmd = up(line);
  if (s.user.locked) { closeSession(s); return; }
  // The connect-time question comes before any command: this line has no screen yet.
  if (s.state == TERMINAL_ASK) { terminalAnswer(s, cmd); return; }
  if (s.pageNode && isSysop(s) && (cmd == "/A" || cmd == "/R")) { answerPage(s, cmd == "/A"); return; }
  bool sysopState = s.state == SYSOP_MENU || s.state == SYSOP_USERS || s.state == SYSOP_DOORS || s.state == SYSOP_ADD_PASSWORD ||
                    s.state == SYSOP_DELETE_CONFIRM || s.state == SYSOP_USER_EDIT || s.state == SYSOP_USER_FIELD || s.state == SYSOP_ADD_HANDLE || s.state == SYSOP_NODES || s.state == SYSOP_LOG_ASK || s.state == SYSOP_UPLOADS;
  if (sysopState && !isSysop(s)) {
    s.hideInput = false;
    s.editId = 0;
    mainMenu(s);
    return;
  }
  if (s.authenticated && !canJoinConference(s.user, s.conference)) {
    s.conference = 0;
    mainMenu(s);
    return;
  }
  loginCommand(s, line, cmd) || mainCommand(s, line, cmd) || sysopCommand(s, line, cmd) || userEditorCommand(s, line, cmd) ||
    uploadCommand(s, line, cmd) || fileCommand(s, line, cmd) || messageCommand(s, line, cmd) || onelinerCommand(s, line, cmd) || doorCommand(s, line, cmd);
}
static void input(Session &s, const String &bytes) {
  if (bytes.length()) s.lastAt = millis();   // P43: any key keeps the line (the idle warning says so)
  // While a picture or file is streaming, keys belong to the stream: space
  // pauses and resumes, anything else skips to the end.
  if (s.state == READER && !streaming(s)) { readerInput(s, bytes); return; }
  if (s.state == FILE_IMAGE && !streaming(s)) { imageKey(s, bytes); return; }
  if (s.state == FILE_MUSIC && !streaming(s)) { musicKey(s, bytes); return; }
  if (streaming(s)) {
    bool space = false, other = false;
    for (size_t i = 0; i < bytes.length(); ++i) {
      char c = bytes[i];
      // Telnet sends Enter as CR NUL or CR LF. The CR started the picture;
      // its NUL or LF can arrive a moment later and must not skip it.
      if (c == 0) continue;
      if (c == '\n' && s.ignoreNextLf) { s.ignoreNextLf = false; continue; }
      if (c == ' ') space = true;
      else other = true;
    }
    if (!space && !other) return;
    // P49: at "Press any key" (a bulletin still drawing) SPACE is a key, not a pause: it skips to the end.
    if (space && !other && s.state != BULLETIN) s.paused = !s.paused;
    else { if (bytes.indexOf('\r') >= 0) s.ignoreNextLf = true; skipStream(s); }
    return;
  }
  for (uint16_t i = 0; i < bytes.length() && s.used && s.state != GOODBYE; ++i) { char c = bytes[i];
    // A terminal report that reaches the line editor (a cursor position answer the board never
    // asked for, an escape a pasted picture contained) is not text: swallow the sequence whole
    // instead of typing "[24;80R" into a handle or onto the screen.
    if (s.inEsc) {
      bool final = (uint8_t)c >= 0x40 && (uint8_t)c <= 0x7e;
      if (s.inEsc == 1) s.inEsc = (c == '[' || c == 'O') ? 2 : 0;
      else if (final || ++s.inEscLen > 12) s.inEsc = 0;
      continue;
    }
    if (c == 27) { s.inEsc = 1; s.inEscLen = 0; continue; }
    // The Enter a line-mode client sends after a hotkey belongs to that key, not to the next prompt.
    if (s.eatEnterUntil) {
      if ((c == '\r' || c == '\n' || c == 0) && !s.input.length() && (int32_t)(s.eatEnterUntil - millis()) > 0) {
        if (c == '\r') s.ignoreNextLf = true; else if (c == '\n') s.ignoreNextLf = false;
        if (c != 0) s.eatEnterUntil = 0;
        continue;
      }
      s.eatEnterUntil = 0;
    }
    // C1: a letter at a key screen acts at once. It waits hotkeyTick's moment first: a second key
    // right behind it (a pasted word, a tool, Telnet in line mode) makes a typed word (C10).
    if (s.hotKey) {
      char h = s.hotKey; s.hotKey = 0;
      if (!s.hideInput) write(s, String(h));
      s.input += h;
    } else if (!s.input.length() && hotkeyState(s)) {
      if (c == ' ' && !anyKeyState(s)) continue;   // a tap or a stray space is not the start of a word
      if (s.state == CHAT) { if (c == 'q' || c == 'Q') { s.hotKey = c; s.hotAt = millis(); continue; } }   // a lone Q leaves; anything after it makes a line
      else if ((uint8_t)c < 0x80 && (isalpha((unsigned char)c) || c == '?' || (s.state == BULLETIN && c >= ' ') || (anyKeyState(s) && s.state != BULLETIN && c > ' ') || (s.state == NOTEBOOK && c >= '1' && c <= '9') || (s.state == TERMINAL_ASK && c >= '1' && c <= '3'))) { s.hotKey = c; s.hotAt = millis(); continue; }
    }
    // CRLF is one Enter key.  Without this guard the LF becomes a phantom
    // handle/command in Telnet clients such as PuTTY.
    if (c == '\r') { if (!s.hideInput) say(s); String line = s.input; s.input = ""; s.ignoreNextLf = true; handleLine(s, line); }
    else if (c == '\n') { if (s.ignoreNextLf) { s.ignoreNextLf = false; continue; } if (!s.hideInput) say(s); String line = s.input; s.input = ""; handleLine(s, line); }
    else if (c == 8 || c == 127) {
      // One key, however many bytes: back over the tails of a UTF-8 glyph, or the line keeps a
      // fragment that no code page can draw.
      if (s.input.length()) {
        size_t at = s.input.length() - 1;
        while (at && ((uint8_t)s.input[at] & 0xc0) == 0x80) at--;
        s.input.remove(at);
        write(s, "\b \b");
      }
    }
    else if ((uint8_t)c >= 32 && s.input.length() < 900) {
      // A whole glyph is echoed and stored as one key (a CP437 or UTF-8 name in a handle field).
      uint8_t tail = utf8Tail((uint8_t)c);
      size_t width = tail && (size_t)tail < bytes.length() - i ? (size_t)tail + 1 : 1;
      String glyph = width > 1 ? bytes.substring(i, i + width) : String(c);
      i += (uint16_t)(width - 1);
      s.input += glyph;
      write(s, s.hideInput ? String("*") : glyph);   // P26: a password shows a star per key
    }
  }
}
// bbsTick: a letter that nobody followed within HOTKEY_MS is a hotkey. It is echoed and run as the
// one-letter line it stands for, and the Enter that a line-mode client sends after it is eaten.
static constexpr uint32_t HOTKEY_MS = 120;
static void hotkeyTick(uint32_t now) {
  for (auto &s : sessions) {
    if (!s.used || !s.hotKey || msSince(now, s.hotAt) < HOTKEY_MS) continue;
    char c = s.hotKey; s.hotKey = 0;
    if (!hotkeyState(s) || s.input.length()) continue;
    s.eatEnterUntil = now + 700;
    if (!s.hideInput) { write(s, String(c)); say(s); }
    handleLine(s, String(c));
  }
}