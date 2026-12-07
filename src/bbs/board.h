#pragma once
// Message reading, menus, login and node allocation.
// Part of the single TinyBBS translation unit: included in order from main.cpp.

static void keysHelp(Session &s);  // bbs/help.h: ? on any key screen
static bool sysopOnline(const Session &s) {
  for (auto &n : sessions) if (n.used && &n != &s && isSysop(n)) return true;
  return false;
}
// Only what works for this caller: no file cabinets without an open area, no
// bulletins without one to read, no page when no SysOp is on.
static void mainMenu(Session &s) {
  s.state = MAIN; activity(s, "MAIN MENU");
  bool files = false, bulletins = false;
  for (size_t i = 0; i < fileAreas.size(); ++i) files |= listedArea(s, i);
  for (const auto &b : board.bulletins) bulletins |= canSee(s.user, b.level, b.flag);
  std::vector<MenuItem> items;
  items.push_back({"M", "Message bases"});
  items.push_back({"N", "New scan"});
  if (files) items.push_back({"F", "File cabinets"});
  items.push_back({"A", "ANSI gallery"});
  items.push_back({"D", "Doors & games"});
  items.push_back({"C", "Node chat"});
  if (bulletins) items.push_back({"B", "Bulletins"});
  items.push_back({"W", "Who is online"});
  if (sysopOnline(s)) items.push_back({"O", "Page SysOp"});
  items.push_back({"U", "User list"});
  if (onelinerCap) items.push_back({"L", "One-liners"});   // only on a card with the wall on (core/oneliners.h)
  items.push_back({"S", "System info"});
  items.push_back({"?", "Help"});
  if (!notesTable.empty()) items.push_back({"K", "Notebook"});   // only on a card with a notes table (core/notes.h)
  items.push_back({"G", "Goodbye"});
  if (isSysop(s)) items.push_back({"Z", "SysOp console", "\x1b[1;35m"});
  showMenu(s, "MAIN", items, board.name + " // MAIN BOARD");
  // P17: the one rule a new caller needs, once per call, under the first main menu.
  if (!s.keyHint) {
    s.keyHint = true;
    say(s, s.ansi ? "\x1b[0;36mPress a letter. No ENTER needed. ? shows the keys, X comes back here.\x1b[0m" : "Press a letter. No ENTER needed. ? shows the keys, X comes back here.");
  }
  prompt(s, "\x1b[1;33mMain Board Command? \x1b[0m");
}
// The gallery's G browses the first file area whose folder name has ANSI in it.
static int galleryArea(const Session &s) {
  for (size_t i = 0; i < fileAreas.size(); ++i) if (listedArea(s, i) && up(fileAreas[i].folder).indexOf("ANSI") >= 0) return i;
  return -1;
}
static void ansiGallery(Session &s) {
  s.state = ANSI_GALLERY;
  activity(s, "ANSI GALLERY");
  std::vector<MenuItem> items;
  if (s.ansi) {  // pictures: not for an ASCII caller
    items.push_back({"A", "Login splash"});
    items.push_back({"F", "File cabinet screen"});
  }
  if (galleryArea(s) >= 0) items.push_back({"G", "Browse ANSI / ASCII files"});
  items.push_back({"Q", "Main Board"});
  showMenu(s, "GALLERY", items, "ANSI GALLERY");
  prompt(s, "Gallery command? ");
}
// FILES.ANS is the header art; the areas below it come from the card.
// The [FILES] section in MENUS.INI puts the list inside the art's option
// area; areas that do not fit, and every card without that section, keep
// listing below the picture.
static void fileMenu(Session &s) {
  s.state = FILE_MENU; activity(s, "FILE AREAS");
  if (s.ansi) write(s, "\x1b[0m\x1b[2J\x1b[H");  // FILES.ANS carries no CLS: the cabinet takes the screen, it does not stack under the main menu
  const MenuLayout *m = findMenu("FILES");
  art(s, m && m->art.length() ? m->art.c_str() : "/BBS/ANSI/MENUS/FILES.ANS", "\x1b[1;36mFILE CABINETS\x1b[0m");
  bool slots = s.ansi && m && m->rows && m->height;
  size_t cap = slots ? (size_t)m->rows * m->columns : 0;
  bool below = false;  // the cursor has been parked under the picture: home there only once
  uint32_t n = 0;
  for (size_t i = 0; i < fileAreas.size(); ++i) {
    if (!listedArea(s, i)) continue;
    const FileArea &a = fileAreas[i];
    char row[100];
    snprintf(row, sizeof(row), "\x1b[1;33m[%2lu]\x1b[0m %s%-32.32s\x1b[0m \x1b[0;36m%5u files\x1b[0m", (unsigned long)++n,
             a.flag.length() ? "\x1b[1;35m" : "\x1b[1;37m", a.name.c_str(), a.files);
    if (n <= cap) write(s, "\x1b[" + String(m->row + (n - 1) / m->columns) + ";" + String(m->col + ((n - 1) % m->columns) * m->width) + "H" + row);
    else {
      if (!below) { write(s, "\x1b[" + String(m->height + 1) + ";1H"); below = true; }  // the overflow goes below the art, not on it
      say(s, "  " + String(row));
    }
  }
  if (!n) {
    if (slots && !below) { write(s, "\x1b[" + String(m->height + 1) + ";1H"); below = true; }
    say(s, "  No file areas are open to you tonight.");
  }
  String q = "\x1b[1;33m[Q]\x1b[0m Main Board";
  if (slots && n < cap) write(s, "\x1b[" + String(m->row + n / m->columns) + ";" + String(m->col + (n % m->columns) * m->width) + "H" + q);  // Q takes the next slot, as in the other menus
  else {
    if (slots && !below) { write(s, "\x1b[" + String(m->height + 1) + ";1H"); below = true; }
    say(s, "  " + q);
  }
  if (slots && !below) write(s, "\x1b[" + String(m->height + 1) + ";1H");  // the prompt waits below the picture
  prompt(s, "File area #, then ENTER: ");
}
// The door table (doors/doors.h) is the list: a new door shows up by itself.
static void doorMenu(Session &s) {
  s.state = DOOR_MENU; activity(s, "DOORS & GAMES");
  std::vector<MenuItem> items;
  for (const Door &d : DOORS) items.push_back({String(d.keys[0]), doorName(d.keys[0], d.name)});
  items.push_back({"Q", "Main Board"});
  showMenu(s, "DOORS", items, "DOORS & GAMES");
  prompt(s, "Door command? ");
}
static void applyTerminalFlags(Session &s);  // below: what the account says its terminal speaks
static void finishLogin(Session &s) {
  s.authenticated = true;
  applyTerminalFlags(s);  // the account may know what this terminal speaks
  // Older cards could already contain a SYSOP-named account created before
  // the level/flag bootstrap rule was added.  SYSOP is the reserved primary
  // operator identity, so normalize that record on its next successful login
  // instead of leaving the caller trapped behind the console gate forever.
  bool repairedSysop = false;
  if (s.user.normalized == "SYSOP") {
    String flags = up(s.user.flags);
    bool flagged = ("," + flags + ",").indexOf(",SYSOP,") >= 0;
    if (s.user.level != 255 || !flagged || s.user.locked) {
      s.user.level = 255;
      s.user.locked = false;
      if (!flagged) {
        if (flags.length()) flags += ",";
        flags += "SYSOP";
        s.user.flags = flags;
      }
      repairedSysop = true;
      trace("SYSOP_REPAIR", "normalized primary SYSOP account");
    }
  }
  s.user.calls++;
  if (!touchUser(s.user)) say(s, "\r\nWarning: user statistics were not saved. See Serial console.");
  if (repairedSysop) say(s, "\r\nPrimary SYSOP account normalized: level 255, SYSOP flag.");
  callers++; loadPointer(s); loadUserNotes(s); event("LOGIN", s.user.handle + " node " + s.node); trace("LOGIN_OK", s.user.handle + " node " + s.node); activity(s, "BULLETINS");
  say(s, "\r\nCaller #" + String(callers) + "  Security: " + String(s.user.level) + "  Conference: " + confName(s.conference));
  // Mandatory bulletins from BULLETINS.INI are shown at every login. The first one takes the
  // screen: card art carries no CLS (showWelcome and the GOODBYE picture are cleared the same
  // way), so without this the picture stacks under the login line in whatever colour was last set.
  bool shown = false;
  for (const auto &b : board.bulletins)
    if (b.mandatory && canSee(s.user, b.level, b.flag)) {
      if (!shown && s.ansi) write(s, "\x1b[0m\x1b[2J\x1b[H");
      showBulletin(s, b); shown = true;
    }
  if (!shown) say(s, "Welcome to " + board.name + ".");
  notesOn(s, NK_LOGIN, "");
  s.state = BULLETIN; prompt(s, "Press any key for the Main Board: ");
}
// The login splash. WELCOME.ANS carries no CLS: start on a clean screen, so the banner
// does not stack under the terminal question or under a cancelled new-user registration.
static void showWelcome(Session &s) {
  if (s.ansi) {
    write(s, "\x1b[0m\x1b[2J\x1b[H");
    art(s, board.welcome.c_str(), board.name);
  } else say(s, board.name);
}
static void loginPrompt(Session &s) {
  s.state = LOGIN_CHOICE;
  activity(s, "AWAITING LOGIN");
  showWelcome(s);
  prompt(s, "(N)ew user, (L)ogin, or (G)oodbye? ");
}
// How the board draws for this caller. A Telnet line is asked on connect (net/telnet.h) unless
// SYSTEM.INI pins the page; terminalText() in core/session.h is what the screens show.
// `terminal` stays empty until the line says something: a name it sent, or the probe it answered.
static void newSession(Session &s);
static void closeSession(Session &s);
// An account can say what its caller's terminal speaks, over what this connection managed to
// answer: the Flags field of the record (UTF8, CP437 or ASCII), set by the SysOp in the user
// editor. A board-wide SYSTEM.INI pin and a detected terminal both lose to it.
static void applyTerminalFlags(Session &s) {
  if (hasFlag(s.user, "ASCII")) s.ansi = false;
  if (s.web) return;
  if (hasFlag(s.user, "UTF8")) { s.charset = CHARSET_UTF8; s.terminal = "account utf8"; }
  else if (hasFlag(s.user, "CP437")) { s.charset = CHARSET_CP437; s.terminal = "account cp437"; }
}
// A terminal that answers after the window closed (a slow CHARSET reply, or one that arrived
// while the board was asking): the question is answered, so draw the first screen.
static void terminalLearned(Session &s) {
  if (!s.charsetSaid || !s.used) return;
  if (s.detecting) return;                     // the normal path: tickTelnet ends the window
  if (s.state == TERMINAL_ASK || s.state == DEAD) newSession(s);
}
// Keys typed while the line was being asked (an ENTER pressed at "connecting" is the common
// one) belong to the screen that follows, so they are replayed rather than lost.
static void replayDetectKeys(Session &s) {
  if (!s.detectKeys.length()) return;
  String keys = s.detectKeys;
  s.detectKeys = "";
  input(s, keys);
}
static void detectAnswer(Session &s) {
  if (!s.detecting) return;
  s.detecting = false;
  trace("TERMINAL", String("node ") + s.node + " " + terminalText(s) + " (" + (s.terminal.length() ? s.terminal : String("silent")) + ")");
  // Ask unless the line said what it draws. A cursor report answers the probe and nothing else:
  // it says the line draws ANSI, not which page (net/telnet.h reads no code page from a name),
  // so a plain macOS Terminal or PuTTY that only answers the probe used to get the DOS page by
  // silence. ENTER at the question is still the old ANSI-BBS default.
  if (!s.charsetSaid) {  // nothing declared a code page: ask it (SPEC 6)
    s.state = TERMINAL_ASK;
    activity(s, "DETECTING TERMINAL");
    if (s.ansi) write(s, "\x1b[0m\x1b[2J\x1b[H");  // a DOS screen drew the probe's mark as glyphs
    say(s, "Your terminal did not say what it draws.");
    say(s, "1) ANSI art, DOS code page   2) ANSI art, UTF-8   3) plain text, no art");
    prompt(s, "Terminal (1, 2 or 3, ENTER for 1): ");
    replayDetectKeys(s);
    return;
  }
  newSession(s);
  replayDetectKeys(s);
}
// The answer to that question: which code page to draw in, or no art at all.
static void terminalAnswer(Session &s, const String &cmd) {
  if (cmd == "2" || cmd == "U" || cmd == "UTF8") s.charset = CHARSET_UTF8;
  else if (cmd == "3" || cmd == "T" || cmd == "ASCII" || cmd == "PLAIN") s.ansi = false;
  else if (cmd == "G" || cmd == "Q") { closeSession(s); return; }
  else if (cmd.length() && cmd != "1" && cmd != "A" && cmd != "ANSI") { prompt(s, "1, 2 or 3, ENTER for 1: "); return; }
  s.terminal = s.ansi ? (s.charset == CHARSET_UTF8 ? "asked utf8" : "asked cp437") : "asked plain";
  newSession(s);
}
static void newSession(Session &s) {
  s.connectedAt = s.lastAt = s.lastPoll = millis();
  loginPrompt(s);
}
static void leaveChat(Session &s, const char *why);  // bbs/chat.h
static void closeSession(Session &s) {
  if (!s.used) return;
  if (s.state == CHAT) leaveChat(s, "lost carrier.");
  if (playingMud(s)) mudBroadcastRoom(s, s.user.handle + " loses carrier.");
  if (s.duelNode) duelLostCarrier(s);
  trace("SESSION_CLOSE", String("node ") + s.node + " " + (s.user.handle.length() ? s.user.handle : "anonymous"));
  // P49: the log says why the line closed, so a drop can be told from the board (idle, goodbye, locked) and from the peer (the caller or the tunnel).
  const uint32_t quietSec = msSince(millis(), s.lastAt) / 1000;
  const char *why = s.user.locked ? "account locked" : s.state == GOODBYE ? "goodbye" : quietSec * 1000 >= (s.authenticated ? SIGNED_IN_TIMEOUT_MS : LOGIN_TIMEOUT_MS) - 1000 ? "no key for the idle limit" : "closed by the peer";
  event("LOGOFF", (s.user.handle.length() ? s.user.handle : String("anonymous")) + " node " + s.node + ", " + String(msSince(millis(), s.connectedAt) / 60000) + " min, " + why + " (last key " + String(quietSec) + " s ago)");
  if (s.socket) s.socket.stop();
  if (s.wsClient) wsHangups.push_back(s.wsClient);
  s = Session();
}
static Session *allocate(bool web, NetClient incoming = NetClient()) {
  for (uint8_t i = 0; i < board.maxNodes; ++i) if (!sessions[i].used) {
    Session &s = sessions[i];
    s = Session();
    s.used = true; s.web = web; s.socket = incoming;
    if (!web) s.cps = 0; /* Telnet: full speed */
    s.node = i + 1; s.token = salt();
    // The line's clock starts when the slot opens, not when its first screen is drawn: a Telnet
    // line spends the detection window before newSession(), and bbsTick's idle check would read
    // lastAt = 0 as a silence as long as the process has been up and close the line at once.
    s.connectedAt = s.lastAt = s.lastPoll = millis();
    // A browser line is UTF-8 with ANSI escapes; a Telnet line is asked what it speaks, unless
    // SYSTEM.INI pins the page. The first screen waits for the answer (net/telnet.h).
    s.terminal = web ? "web" : String();
    if (web) s.charset = CHARSET_UTF8;
    else if (board.telnetCharset == TELNET_UTF8) { s.charset = CHARSET_UTF8; s.terminal = "pinned utf8"; }
    else if (board.telnetCharset == TELNET_CP437) { s.charset = CHARSET_CP437; s.terminal = "pinned cp437"; }
    else { s.charset = CHARSET_CP437; s.detecting = true; s.detectAt = millis(); }
    if (!s.detecting) newSession(s);
    event("CONNECT", String("node ") + s.node + (web ? " web" : " telnet"));
    trace("SESSION_OPEN", String("node ") + s.node + (web ? " web" : " telnet"));
    return &s;
  }
  trace("SESSION_REJECT", "all nodes busy");
  return nullptr;
}
static Session *webSession(uint8_t node, const String &token) { if (!node || node > MAX_NODES) return nullptr; Session &s = sessions[node - 1]; return s.used && s.web && s.token == token ? &s : nullptr; }
