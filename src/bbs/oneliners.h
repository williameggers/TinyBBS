#pragma once
// The one-liner wall screens: L on the main menu while `oneliners=` in
// SYSTEM.INI is above 0 (the records are in core/oneliners.h). The screen
// is a small ANSI header, then the wall: up to ten rows of "number, text",
// oldest first, newest
// last, one screen with no paging. The date and the handle are not shown:
// the board recognises the caller's own lines from the record, and only
// the SysOp's kill question names the author. Writing takes the message
// line editor's style - type a line, ENTER, /S saves - limited to one
// line, so a second line replaces the first. A caller kills their own
// lines, the SysOp kills any: K or a number, then a y/N question (C5).
//   wall    keys: W write, K or a number to kill, Q back, X main, ? keys, ENTER redraws
//   write   line screen: text (replaces the pending line), /S /A /L /C /R 1 text /D 1 /?
//   kill    a number then ENTER, or the keys straight away; then Y/N
// Part of the single TinyBBS translation unit: included in order from
// bbs_core.h, after bbs/notebook.h.

static void onelinerWall(Session &s);

// Whose line this is stays in the record, off the wall.
static bool onelinerMine(const Session &s, const Oneliner &o) {
  return s.user.id && up(o.handle) == s.user.normalized;
}
static bool onelinerCanKill(const Session &s, const Oneliner &o) { return isSysop(s) || onelinerMine(s, o); }
static bool onelinerHasKillable(const Session &s) {
  for (const auto &o : oneliners) if (onelinerCanKill(s, o)) return true;
  return false;
}

static const char *ONELINER_PROMPT = "One-liner command? ";
static void onelinerWall(Session &s) {
  s.state = ONELINER; s.onelinerKill = 0;
  activity(s, "ONE-LINERS");
  if (s.ansi) write(s, "\x1b[0m\x1b[2J\x1b[H");  // ONELINERS.ANS carries no CLS: redraws must start clean
  art(s, "/BBS/ANSI/MENUS/ONELINERS.ANS", "\r\n\x1b[1;36m  " + shortName() + " // ONE-LINERS\x1b[0m");
  if (oneliners.empty()) say(s, "  \x1b[0;36mThe wall is empty. W writes the first one.\x1b[0m");
  for (size_t i = 0; i < oneliners.size(); ++i) {
    String num = String((unsigned)(i + 1));
    if (num.length() < 2) num = " " + num;
    say(s, String("  \x1b[1;33m") + num + "\x1b[0m  " + oneliners[i].text);
  }
  say(s, "");
  String keys = "  \x1b[1;33m[W]\x1b[0m Write";
  if (onelinerHasKillable(s)) keys += "   \x1b[1;33m[K]\x1b[0m Kill";
  keys += "   \x1b[1;33m[Q]\x1b[0m Back";
  say(s, keys);
  say(s, "");
  prompt(s, ONELINER_PROMPT);
  notesOn(s, NK_SCREEN, "ONELINERS");
}

// Write: the message line editor's style, one line only. No download
// credit - posting messages already earns that (credits_per_message).
static const char *ONELINER_BODY_PROMPT = " 1: ";
static void onelinerHelp(Session &s) {
  say(s, "\x1b[1;36mOne line, " + String((unsigned)ONELINER_TEXT_MAX) + " characters at most. Type it, then ENTER. Typing again replaces it.\x1b[0m");
  say(s, "\x1b[1;36m/S adds it to the wall, /A aborts, /L lists, /C clears, /R 1 text replaces,\x1b[0m");
  say(s, "\x1b[1;36m/D 1 deletes the line, /? shows this.\x1b[0m");
}
static void onelinerWrite(Session &s) {
  s.draft = ""; s.draftLines = 0;
  s.state = ONELINER_BODY; activity(s, "WRITING A ONE-LINER");
  say(s, "");
  onelinerHelp(s);
  prompt(s, ONELINER_BODY_PROMPT);
}
static void onelinerBody(Session &s, String &line, const String &cmd) {
  if (cmd == "/A") { say(s, "One-liner not written."); onelinerWall(s); return; }
  if (cmd == "/S") {
    if (!s.draft.length()) { say(s, "Nothing to add yet. Type your line, or /A to abort."); prompt(s, ONELINER_BODY_PROMPT); return; }
    Oneliner made;
    if (onelinerAdd(s.user.handle, s.draft, made)) {
      s.draft = ""; s.draftLines = 0;
      event("ONELINER", s.user.handle + " #" + String(made.id) + ": " + made.text);
      say(s, "\x1b[1;32mAdded to the wall.\x1b[0m");
    } else say(s, "Not added: the wall could not be written.");
    onelinerWall(s);
    return;
  }
  if (cmd == "/L") { listDraft(s); prompt(s, ONELINER_BODY_PROMPT); return; }
  if (cmd == "/?" || cmd == "/H") { onelinerHelp(s); prompt(s, ONELINER_BODY_PROMPT); return; }
  if (cmd == "/C" || tokenAt(cmd, 0) == "/D") {
    uint32_t n;
    if (cmd != "/C" && !(readNumber(tokenAt(cmd, 1), n) && n == 1)) { say(s, "One-liners have one line: /C clears it."); prompt(s, ONELINER_BODY_PROMPT); return; }
    s.draft = ""; s.draftLines = 0; say(s, "Cleared."); prompt(s, ONELINER_BODY_PROMPT); return;
  }
  if (tokenAt(cmd, 0) == "/R") {
    uint32_t n;
    if (!readNumber(tokenAt(cmd, 1), n) || n != 1) { say(s, "One-liners have one line: /R 1 text."); prompt(s, ONELINER_BODY_PROMPT); return; }
    String text = textLine(afterTokens(line, 2), ONELINER_TEXT_MAX);
    if (!text.length()) { say(s, "Nothing to replace it with."); prompt(s, ONELINER_BODY_PROMPT); return; }
    s.draft = text; s.draftLines = 1;
    prompt(s, ONELINER_BODY_PROMPT);
    return;
  }
  // A plain line: it becomes (or replaces) the pending one-liner. ENTER
  // alone does nothing here: a blank line is not a one-liner.
  String text = textLine(line, ONELINER_TEXT_MAX);
  if (text.length()) { s.draft = text; s.draftLines = 1; }
  prompt(s, ONELINER_BODY_PROMPT);
}

// K or a number on the wall: the question. A number here picks the line
// again; then yes or no, one key (C5).
static void onelinerAsk(Session &s) {
  if (oneliners.empty() || !onelinerHasKillable(s)) { say(s, "None of these lines is yours to kill."); onelinerWall(s); return; }
  s.state = ONELINER_KILL; s.onelinerKill = 0;
  prompt(s, "Kill which one (1-" + String((unsigned)oneliners.size()) + ", then ENTER; Q back): ");
}
static void onelinerPick(Session &s, uint32_t n) {
  if (!n || n > oneliners.size()) { say(s, "No such one-liner."); onelinerAsk(s); return; }
  const Oneliner &o = oneliners[n - 1];
  if (!onelinerCanKill(s, o)) { say(s, "You can only kill your own one-liners."); onelinerWall(s); return; }
  s.state = ONELINER_KILL;
  s.onelinerKill = (uint8_t)n;
  String who = isSysop(s) && !onelinerMine(s, o) ? " by " + o.handle : String();
  prompt(s, "\x1b[1;31mKill #" + String((unsigned)n) + who + ": \"" + o.text + "\"? [Y/N]: \x1b[0m");
}
static void onelinerKilled(Session &s) {
  Oneliner gone;
  if (!s.onelinerKill || !onelinerKill(s.onelinerKill, gone)) { say(s, "Not killed: that line is gone."); onelinerWall(s); return; }
  event("ONELINER_KILL", s.user.handle + " #" + String(gone.id) + (onelinerMine(s, gone) ? String("") : String(" of ") + gone.handle));
  say(s, "\x1b[1;32mKilled.\x1b[0m");
  onelinerWall(s);
}
static bool onelinerCommand(Session &s, String &line, const String &cmd) {
  if (s.state == ONELINER) {
    if (cmd == "W") { onelinerWrite(s); return true; }
    if (cmd == "K") { onelinerAsk(s); return true; }
    if (cmd == "Q" || cmd == "X") { mainMenu(s); return true; }
    if (cmd == "?") { keysHelp(s); return true; }
    uint32_t n;
    if (line.length() && readNumber(line, n)) { onelinerPick(s, n); return true; }
    if (!cmd.length()) { onelinerWall(s); return true; }   // C2: ENTER redraws
    say(s, "Not a key here. W writes, ? shows the keys."); prompt(s, ONELINER_PROMPT);
    return true;
  }
  if (s.state == ONELINER_BODY) { onelinerBody(s, line, cmd); return true; }
  if (s.state == ONELINER_KILL) {
    if (cmd == "X") { mainMenu(s); return true; }
    if (s.onelinerKill && (s.onelinerKill > oneliners.size() || !onelinerCanKill(s, oneliners[s.onelinerKill - 1]))) {
      say(s, "The wall changed under the question."); onelinerWall(s); return true;
    }
    if (!s.onelinerKill) {   // picking a number
      if (cmd == "Q") { onelinerWall(s); return true; }
      if (cmd == "?") { keysHelp(s); return true; }
      uint32_t n;
      if (line.length() && readNumber(line, n)) { onelinerPick(s, n); return true; }
      if (!line.length()) { prompt(s, "Kill which one (1-" + String((unsigned)oneliners.size()) + ", then ENTER; Q back): "); return true; }
      say(s, "Type the number of the line, or Q goes back."); prompt(s, "Kill which one (1-" + String((unsigned)oneliners.size()) + ", then ENTER; Q back): ");
      return true;
    }
    if (cmd == "Y" || cmd == "YES") { onelinerKilled(s); return true; }
    if (cmd == "N" || cmd == "NO" || cmd == "Q") { say(s, "Not killed."); onelinerWall(s); return true; }
    uint32_t n;
    if (line.length() && readNumber(line, n)) { onelinerPick(s, n); return true; }
    if (cmd == "?") { keysHelp(s); return true; }
    say(s, "Y kills it, N keeps it."); onelinerPick(s, s.onelinerKill);
    return true;
  }
  return false;
}
