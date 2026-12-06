#pragma once
// Node chat. The board holds the last chat lines in RAM and draws a chat screen as a whole
// page: the lines, a note for this caller alone, the prompt, and the bar on the caller's own
// last row. Nothing here leans on a scroll region (ESC[1;23r) or on saving the cursor
// (ESC s / ESC u): the ANSI-BBS subset a terminal such as SyncTERM's ANSI filter implements has
// neither, and the bar then walked off the screen one row per entered line. Absolute cursor
// addressing is in that subset, and a redrawn page is what the reader already does
// (core/reader.h). Every line is saved to /BBS/LOGS/CHAT.LOG; after a restart the window is
// filled from it, and /H reads the longer history.
// Part of the shared core: included in order from src/bbs_core.h.

static const char *CHAT_LOG = "/BBS/LOGS/CHAT.LOG";
static const char *CHAT_OLD = "/BBS/LOGS/CHAT.OLD";
static constexpr uint32_t CHAT_LOG_MAX = 128 * 1024;  // then CHAT.OLD, a fresh log
static constexpr uint8_t CHAT_HISTORY = 200;          // /H: lines read back from the log
static constexpr size_t CHAT_LINES = 24, CHAT_NOTES = 6;

// One saved chat line, and who spoke it (0: a notice). The window holds whole lines: a screen
// row is a caller's width, and two callers can have different terminals.
struct ChatLine { String text; uint8_t node; };
static std::vector<ChatLine> chatLines;
static bool chatSeeded = false;

static String chatHere() {
  String names;
  for (auto &n : sessions) if (n.used && n.state == CHAT) { if (names.length()) names += ", "; names += n.user.handle; }
  return names;
}

// ---------- the screen arithmetic ---------------------------------------------------------
// Columns a string takes on the screen. An escape sequence draws nothing; the tail bytes of a
// UTF-8 glyph belong to the glyph in front of them.
static size_t chatWidth(const String &s) {
  size_t w = 0;
  for (size_t i = 0; i < s.length(); ++i) {
    uint8_t c = (uint8_t)s[i];
    if (c == 27) {
      size_t j = i + 1;
      if (j < s.length() && (s[j] == '[' || s[j] == 'O')) ++j;
      while (j < s.length() && !((uint8_t)s[j] >= 0x40 && (uint8_t)s[j] <= 0x7e)) ++j;
      i = j;
      continue;
    }
    if ((c & 0xc0) == 0x80) continue;
    w++;
  }
  return w;
}
// The first `cols` columns of a string, never cut inside a glyph. Plain text only (handles).
static String chatCut(const String &s, size_t cols) {
  size_t w = 0, i = 0;
  while (i < s.length() && w < cols) {
    uint8_t c = (uint8_t)s[i];
    size_t len = 1;
    if (c >= 0xc0) while (len < 4 && i + len < s.length() && ((uint8_t)s[i + len] & 0xc0) == 0x80) ++len;
    i += len; w++;
  }
  return s.substring(0, i);
}
// A line cut into rows of at most `cols` columns. Escapes cost no column and are carried whole;
// a colour that started on the row above is restarted on this one; CR and LF start a row.
static std::vector<String> chatFold(const String &text, size_t cols) {
  std::vector<String> out;
  String row, style;
  size_t w = 0;
  for (size_t i = 0; i < text.length(); ++i) {
    uint8_t c = (uint8_t)text[i];
    if (c == '\r' || c == '\n') {
      if (c == '\r' && i + 1 < text.length() && text[i + 1] == '\n') ++i;
      out.push_back(row); row = style; w = 0;
      continue;
    }
    if (c == 27) {
      String seq;
      seq += (char)27;
      size_t j = i + 1;
      if (j < text.length() && (text[j] == '[' || text[j] == 'O')) { seq += text[j]; ++j; }
      while (j < text.length() && !((uint8_t)text[j] >= 0x40 && (uint8_t)text[j] <= 0x7e)) { seq += text[j]; ++j; }
      if (j < text.length()) seq += text[j];
      row += seq;
      if (seq.length() && seq[seq.length() - 1] == 'm') style = (seq == "\x1b[0m") ? String() : style + seq;
      i = j;
      continue;
    }
    size_t len = 1;
    if (c >= 0xc0) while (len < 4 && i + len < text.length() && ((uint8_t)text[i + len] & 0xc0) == 0x80) ++len;
    if (w >= cols) { out.push_back(row); row = style; w = 0; }
    for (size_t k = 0; k < len; ++k) row += text[i + k];
    w++; i += len - 1;
  }
  if (row.length() || out.empty()) out.push_back(row);
  return out;
}
// The caller's screen, as far as the board knows it: 24 rows and 80 columns until the line
// says otherwise (net/telnet.h asks, the browser page tells), and never too small to use.
static size_t chatRows(const Session &s) { return s.screenRows >= 12 ? (size_t)s.screenRows : 24; }
static size_t chatCols(const Session &s) { return s.screenCols >= 40 ? (size_t)s.screenCols : 80; }

// The bar: who is here and the keys, on the caller's last row. One column short of the screen
// like the reader's, so a terminal that wraps as it writes cannot scroll it away.
static String chatBar(const Session &s) {
  size_t cols = chatCols(s);
  String bar = " NODE CHAT  Here: " + chatHere();
  String keys = String("  Q quit  /W who") + (isSysop(s) ? "  /H history" : "") + " ";
  if (chatWidth(bar) + chatWidth(keys) + 1 > cols) bar = chatCut(bar, cols - chatWidth(keys) - 4) + "...";
  while (chatWidth(bar) + chatWidth(keys) < cols - 1) bar += ' ';
  return bar + keys;
}

// ---------- the window and the saved log --------------------------------------------------
static void chatPush(const String &line, uint8_t node) {
  chatLines.push_back({line, node});
  if (chatLines.size() > CHAT_LINES) chatLines.erase(chatLines.begin(), chatLines.end() - CHAT_LINES);
}
// A line everyone in chat sees, in the colour of a board notice.
static void chatTell(const String &text) { chatPush("\x1b[1;33m*** " + text + " ***\x1b[0m", 0); }
// A caller's own line, with their handle in front of it.
static void chatTellBy(const Session &s, const String &text) {
  chatPush("\x1b[0;36m[" + s.user.handle + "]\x1b[0m " + text, s.node);
}

static void chatLog(const String &who, const String &text) {
  if (!sdReady) return;
  File f = SD_MMC.open(CHAT_LOG, FILE_APPEND);
  if (!f) return;
  bool full = f.size() > CHAT_LOG_MAX;
  f.print(nowText() + "|" + enc(who) + "|" + enc(text) + "\n");
  f.close();
  if (full) { SD_MMC.remove(CHAT_OLD); SD_MMC.rename(CHAT_LOG, CHAT_OLD); }
}
// The last `count` lines of the log, oldest first, as window lines.
static std::vector<String> chatHistory(size_t count) {
  std::vector<String> rows;
  File f = sdReady ? SD_MMC.open(CHAT_LOG, FILE_READ) : File();
  while (f && f.available()) {
    String line = f.readStringUntil('\n');
    if (!line.length()) continue;
    String when = field(line, 0);
    rows.push_back("\x1b[0;37m" + when.substring(5) + "\x1b[0m \x1b[0;36m[" + dec(field(line, 1)) + "]\x1b[0m " + dec(field(line, 2)));
    if (rows.size() > count) rows.erase(rows.begin());
  }
  if (f) f.close();
  return rows;
}
// After a restart the window is empty and the log is not: the last saved lines come back, so an
// entering caller sees a page of chat instead of a blank screen. One read, then RAM only.
static void chatSeed() {
  if (chatSeeded) return;
  chatSeeded = true;
  for (auto &row : chatHistory(CHAT_LINES)) chatPush(row, 0);
}

// ---------- drawing -----------------------------------------------------------------------
// A whole chat page: the window's rows, this caller's note, the bar on the last row and the
// prompt on the row above it. The cursor is left after what the caller has typed, so their next
// key lands on the prompt line without a save/restore the terminal may not have.
static void chatPaint(Session &s) {
  if (!s.ansi) return;
  size_t rows = chatRows(s), cols = chatCols(s);
  std::vector<String> note;
  for (auto &n : s.chatNotes) note.push_back(n);
  if (note.size() + 2 >= rows) note.erase(note.begin(), note.begin() + (note.size() + 2 - rows + 1));
  size_t room = rows - 2 - note.size();

  std::vector<String> shown;
  for (size_t i = chatLines.size(); i > 0 && shown.size() <= room; --i) {
    std::vector<String> folded = chatFold(chatLines[i - 1].text, cols - 1);
    shown.insert(shown.begin(), folded.begin(), folded.end());
  }
  if (shown.size() > room) shown.erase(shown.begin(), shown.end() - room);

  String typed = s.input;
  if (s.hideInput) { String stars; for (size_t i = 0; i < typed.length(); ++i) stars += '*'; typed = stars; }
  std::vector<String> tail = chatFold(typed, cols - 3);   // only the end of a very long line fits
  String drawn = tail.empty() ? String() : tail[tail.size() - 1];

  String out = "\x1b[0m\x1b[2J\x1b[H";
  for (auto &r : shown) out += r + "\r\n";
  for (auto &n : note) out += n + "\r\n";
  out += "\x1b[" + String((int)rows) + ";1H\x1b[0;30;46m" + chatBar(s) + "\x1b[0m";
  out += "\x1b[" + String((int)(rows - 1)) + ";1H\x1b[0m\x1b[K> " + drawn;
  write(s, out);
  s.lastPrompt = "> ";
}
// A line for this caller alone, above the prompt: the idle warning, a page, a SysOp message. It
// cannot go through the window, which every chat screen shares.
static void chatNote(Session &s, const String &text) {
  for (auto &row : chatFold(text, chatCols(s) - 1)) {
    s.chatNotes.push_back(row);
    if (s.chatNotes.size() > CHAT_NOTES) s.chatNotes.erase(s.chatNotes.begin());
  }
  chatPaint(s);
}
// The window changed: draw it on every chat screen. A line that cannot draw escapes has no page
// to redraw, so the new lines are printed for it under its prompt instead.
static void chatRefresh() {
  size_t lines = chatLines.size();
  for (auto &n : sessions) {
    if (!n.used || n.state != CHAT) continue;
    if (n.ansi) { chatPaint(n); n.chatShown = (uint16_t)lines; continue; }
    for (size_t i = n.chatShown; i < lines; ++i) {
      if (chatLines[i].node == n.node) continue;   // their own line: they watched themselves type it
      for (auto &row : chatFold(chatLines[i].text, chatCols(n) - 1)) say(n, row);
    }
    n.chatShown = (uint16_t)lines;
    prompt(n, "> ");
    if (n.input.length() && !n.hideInput) write(n, n.input);
  }
}
// Back at the prompt after an ENTER that drew nothing new.
static void chatReturn(Session &s) {
  if (s.ansi) chatPaint(s);
  else { prompt(s, "> "); if (s.input.length() && !s.hideInput) write(s, s.input); }
}

// ---------- in and out --------------------------------------------------------------------
static void chatResume(Session &s) {
  s.state = CHAT;
  s.chatShown = (uint16_t)chatLines.size();
  chatReturn(s);
}
static void startChat(Session &s) {
  s.hideInput = false;
  s.chatNotes.clear();
  chatSeed();
  s.state = CHAT; activity(s, "CHAT");
  s.chatShown = (uint16_t)chatLines.size();
  chatTell(s.user.handle + " joined the chat.");
  // A line with no bar on it has to be told the same thing in words (docs/INTERACTION.md C8).
  if (!s.ansi) say(s, "Multi-Node Chat. Type and press ENTER to talk. Q leaves.");
  chatRefresh();
}
// Leaving chat, or losing carrier in it: the others are told and their pages redrawn. The
// caller's own screen gets the whole screen back.
static void leaveChat(Session &s, const char *why) {
  s.state = MAIN;
  s.chatNotes.clear();
  chatTell(s.user.handle + " " + String(why));
  chatRefresh();
  if (s.ansi) write(s, "\x1b[0m\x1b[2J\x1b[H");
  else s.lastPrompt = "";
}

static void chatCommand(Session &s, const String &line, const String &cmd) {
  // C8: /Q leaves, and so do the plain words Q, QUIT and EXIT when they are the whole line.
  if (cmd == "/Q" || cmd == "Q" || cmd == "QUIT" || cmd == "EXIT" || cmd == "/QUIT") { leaveChat(s, "left the chat."); mainMenu(s); return; }
  if (cmd == "/W") { chatNote(s, "\x1b[0;37mIn chat: " + chatHere() + "\x1b[0m"); return; }
  if (cmd == "/H" && isSysop(s)) {
    std::vector<String> rows = chatHistory(CHAT_HISTORY);
    if (rows.empty()) { chatNote(s, "No chat saved yet."); return; }
    s.chatNotes.clear();
    chatTell(s.user.handle + " is reading the chat history.");
    chatRefresh();
    s.chatShown = (uint16_t)chatLines.size();
    openRows(s, rows, "Chat history", "SPACE next  B back  Q back to chat", chatResume, nullptr, true);
    return;
  }
  if (!line.length()) { chatReturn(s); return; }
  chatLog(s.user.handle, line);
  s.chatNotes.clear();
  chatTellBy(s, line);
  chatRefresh();
}
