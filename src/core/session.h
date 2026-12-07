#pragma once
// Caller state machine, node pool and output helpers.
// Part of the single TinyBBS translation unit: included in order from main.cpp.

enum State : uint8_t { DEAD, TERMINAL_ASK, LOGIN_CHOICE, LOGIN_HANDLE, LOGIN_PASSWORD, NEW_HANDLE, NEW_PASSWORD, NEW_REAL, NEW_LOCATION, BULLETIN, MAIN, USER_LIST, MSG_MENU, MSG_READ, POST_TO, POST_SUBJECT, POST_BODY, JOIN_CONF, CHAT, SYSOP_MENU, SYSOP_USERS, SYSOP_DOORS, SYSOP_ADD_PASSWORD, SYSOP_DELETE_CONFIRM, ANSI_GALLERY, FILE_MENU, FILE_LIST, DOOR_MENU, QUEST_MENU, QUEST_TAVERN, QUEST_FIGHT, QUEST_RESULT, QUEST_BANK, QUEST_SHOP, DICE_BET, QUEST_DUEL_OFFER, QUEST_DUEL_WAIT, QUEST_DUEL, QUEST_DUEL_RESULT, MUD_MENU, BULLETIN_LIST, MSG_VIEW, POST_PRIVATE, SYSOP_USER_EDIT, SYSOP_USER_FIELD, SYSOP_ADD_HANDLE, SYSOP_NODES, READER, MSG_KILL, FILE_IMAGE, FILE_MUSIC, FILE_UPLOAD_DESC, FILE_UPLOAD_WAIT, SYSOP_UPLOADS, GOODBYE, FILE_ASK, QUEST_ASK, SYSOP_LOG_ASK, NOTEBOOK, ONELINER, ONELINER_BODY, ONELINER_KILL };
// What the caller's terminal draws. The core always writes UTF-8; a line is turned back into
// the DOS code page at the transport boundary (core/stream.h), which is what SyncTERM and
// every other ANSI-BBS terminal wants. The browser is always CHARSET_UTF8.
enum Charset : uint8_t { CHARSET_UTF8, CHARSET_CP437 };
struct Quest {
  uint32_t id = 0, gold = 35, bank = 0, exp = 0;
  uint16_t hp = 30, maxHp = 30, monsterHp = 0;
  uint8_t level = 1, fights = 12, monsterAtk = 0, weapon = 0, armor = 0;
  uint32_t kills = 0, pvpWins = 0, pvpLosses = 0, fame = 0;
  uint32_t day = 0;  // board day the forest fights were last refilled
  String monster;
};
struct MudCharacter {
  uint32_t id = 0, experience = 0, coins = 12;
  uint16_t hp = 24, maxHp = 24;
  uint16_t items = 0, worn = 0;
  int16_t worldX = 0, worldY = 0;
  uint8_t level = 1, boots = 0;
  uint8_t taskType = 0;
  int16_t taskX = 0, taskY = 0;
};
struct Wallet { uint32_t id = 0, gold = 35, bank = 0; };
static bool loadSharedWallet(uint32_t id, Wallet &wallet);
static bool saveSharedWallet(const Wallet &wallet);
// A file queued for paced output: presentation art or a viewed file. Text
// written while a job is queued waits in `after`, so it appears after the file.
struct StreamJob {
  String path;
  uint32_t offset = 0, end = 0;
  bool art = false;        // presentation art: escapes pass through, newlines normalised
  bool ansi = true;
  bool utf8 = false;       // the file is UTF-8; otherwise its high bytes are the DOS code page
  uint8_t column = 0, width = 80;
  bool lineStart = true;
  bool paced = false;      // released at modem speed (ANSI files opened with V)
  uint8_t inEsc = 0, utfLeft = 0;  // art: don't end a chunk inside these
  bool crop = false;       // plain text art wider than the screen: cut, don't wrap
  String after;
};
// The reader (core/reader.h): one pager for text files, ANSI pictures and long
// messages. A text file is indexed by the file offset of each screen line, an
// ANSI picture is drawn into an 80-column cell buffer, a message is ready rows.
struct Session;
enum ReaderKind : uint8_t { READER_TEXT, READER_ANSI, READER_ROWS };
struct Reader {
  ReaderKind kind = READER_ROWS;
  String path, title, hint;
  uint32_t start = 0, end = 0;
  bool utf8 = false, crop = false;
  std::vector<uint32_t> lines;      // READER_TEXT
  std::shared_ptr<uint32_t> cells;  // READER_ANSI: 80 per row, codepoint | attribute << 16
  uint32_t cellRows = 0;
  std::vector<String> rows;         // READER_ROWS
  uint32_t top = 0, playRow = 0;
  bool playing = false;
  String keyEsc;                    // a cursor key's escape sequence, arriving byte by byte
  bool (*onKey)(Session &, const String &) = nullptr;  // the owner's keys, tried first
  void (*onQuit)(Session &) = nullptr;
};
struct Session {
  bool used = false, web = false, ansi = true, hideInput = false, paged = false, ignoreNextLf = false;
  uint8_t node = 0, conference = 0, fileArea = 0; uint16_t userPage = 0; State state = DEAD; NetClient socket;
  String token, input, output, pendingHandle, pendingPass, pendingReal, pendingTo, pendingSubject, activity;
  String editHandle;
  uint32_t editId = 0;
  uint8_t editField = 0;  // user editor: field being changed
  State nodesBack = MAIN;  // where the SysOp node monitor returns to
  uint8_t pendingLevel = 0;
  uint8_t duelNode = 0, duelTurnNode = 0;
  uint16_t fileOffset = 0;
  bool moreFiles = false;
  bool galleryCabinet = false;
  String filePath;  // sub-folder inside the current file area, "" = its top
  String uploadTicket, uploadDesc, uploadPath;  // a browser upload being set up
  uint8_t uploadArea = 0;
  struct { uint16_t number = 0; } viewer;  // the file being viewed, 1-based in its folder
  Reader reader;  // core/reader.h: the pager for files, pictures and long messages
  User user; Quest quest; MudCharacter mud; Wallet wallet;
  uint16_t mudEnemyHp = 0;
  uint8_t mudEnemyKind = 0, mudEnemyPick = 0;
  bool mudEnemyDefeated = false;
  uint32_t connectedAt = 0, lastAt = 0, lastRead = 0;
  bool goodbyeHold = false; uint32_t goodbyeAt = 0;  // cmd_main.h's G: hold the drawn goodbye screen, then close (core/stream.h)
  std::vector<std::pair<uint8_t, uint32_t>> readPtrs;  // last-read message per area
  uint32_t lastPoll = 0;
  uint32_t wsClient = 0;  // live WebSocket for a browser node, 0 = polling
  int8_t wsSecret = -1;   // password masking state last sent over the socket
  uint8_t pageNode = 0;   // SysOp only: node of a caller waiting for an answer
  uint32_t pageUser = 0;  // and that caller's user id
  uint32_t msgId = 0, replyTo = 0;  // message being read; message being answered
  uint32_t msgEdit = 0;  // message being edited, 0 = writing a new one
  String draft; uint8_t draftLines = 0; bool pendingPrivate = false;  // line editor
  // How tall and wide the caller's terminal is, so a fixed bar lands on their own last row
  // (bbs/chat.h). Telnet answers the cursor report the board asks for on connect, the browser
  // page says outright; 24 rows and 80 columns is the board's own model.
  uint8_t screenRows = 24, screenCols = 80;
  std::vector<String> chatNotes;  // bbs/chat.h: lines for this caller alone, above the prompt
  uint16_t chatShown = 0;         // and, on a line that cannot redraw, the window lines it has seen
  // Paced output: write() -> pending (or the last job's `after`) -> output at
  // the line speed -> transport. Jobs stream files between them.
  String pending;
  std::vector<StreamJob> jobs;
  bool paused = false;
  uint32_t paceAt = 0, paceCredit = 0, sentAt = 0;
  uint32_t cps = lineCps;  // modem speed for paced files, characters per second (0 = no limit)
  int8_t wsStream = -1;  // streaming flag last sent over the socket
  bool authenticated = false;
  uint8_t telnetState = 0;
  // The terminal this caller's line speaks, found out on connect (net/telnet.h,
  // docs/SPEC_1.0.md 6 and 31): the code page the output filter uses, and whether to send ANSI
  // escapes at all. `detecting` holds the first screen until the answer (or the guess) arrives.
  uint8_t charset = CHARSET_UTF8;
  bool detecting = false;
  bool charsetSaid = false;  // the caller's terminal named a code page: no need to guess or wait
  bool charsetAsked = false;  // a CHARSET subnegotiation was requested of it
  uint32_t detectAt = 0;
  String terminal = "web";  // what was detected, for the logs and the node monitor
  // The output filter's escape state: a chunk can end inside an escape sequence, and a
  // terminal that cannot draw must not see the rest of it.
  uint8_t escIn = 0, escLen = 0;
  uint8_t inEsc = 0, inEscLen = 0;  // the same, inbound: a report must not be typed as text
  // net/telnet.h: an IAC subnegotiation being read (terminal type, charset), and the answer to
  // the escape probe. A charset or terminal type is a short ASCII string; anything longer is a
  // client that will not tell us anything, so it is dropped.
  uint8_t sbOpt = 0, sbLen = 0; char sb[40] = {0};
  uint8_t probeIn = 0;  // the escape probe's answer, tracked across bytes
  uint8_t probeReports = 0;  // cursor reports answered: the screen size, then the code page test
  String probeBuf;      // the sequence so far, so a cursor key can be handed back to the reader
  String detectKeys;    // keys typed during the window: they belong to the first screen
  // A UTF-8 key that arrives one byte at a time, so the line editor sees whole glyphs.
  char inChar[5] = {0}; uint8_t inLen = 0, inLeft = 0;
  // A letter typed at a key screen waits a moment: more keys right behind it make a typed word
  // (docs/INTERACTION.md, C1 and C10; bbs/commands.h).
  char hotKey = 0; uint32_t hotAt = 0;
  uint32_t eatEnterUntil = 0;  // a hotkey ran: the Enter a line-mode client sends after it (until then, in millis()) is not a line
  State helpBack = MAIN;  // the screen ? was pressed on (bbs/help.h)
  String lastPrompt;      // the last prompt written, drawn again under a timed line (timedLine)
  bool idleWarned = false;  // bbs/runtime.h: the line has been told it closes in 30 seconds
  bool keyHint = false;
  String notes;            // core/notes.h: the ids of the notes this caller holds, in the order seen
  uint8_t nbPage = 0; int16_t nbNote = -1;  // bbs/notebook.h: the page shown, the note open (-1 = the list)   // the one-line key hint under the first main menu of the call was shown
  uint8_t onelinerKill = 0;  // bbs/oneliners.h: the wall line picked for the kill question, 0 = still picking
  char askKey = 0;        // FILE_ASK: the key (V or D) that wants a file number; QUEST_ASK: the Legend key that wants a name, tier or amount
  State askBack = MAIN;   // QUEST_ASK: the Legend screen the question was asked on
};
static Session sessions[MAX_NODES];
static Session *sessionByNode(uint8_t node) {
  if (!node || node > MAX_NODES) return nullptr;
  Session &candidate = sessions[node - 1];
  return candidate.used ? &candidate : nullptr;
}
// What this line was found to speak, in the few words a status column holds (net/telnet.h finds
// it out, core/stream.h draws from it). The browser is UTF-8 by definition.
static String terminalText(const Session &s) {
  if (!s.ansi) return "plain";
  return s.charset == CHARSET_UTF8 ? "ansi utf8" : "ansi cp437";
}
// The caller's terminal size, once something tells us: 24 rows and 80 columns until then. The
// numbers are clamped because what arrives is a report or a string from a client (net/telnet.h
// asks with the connect probe, net/routes.h takes what the browser page says), and a fixed bar
// is drawn on this screen's last row (bbs/chat.h, core/reader.h).
static void setScreenSize(Session &s, long rows, long cols) {
  if (rows >= 12 && rows <= 60) s.screenRows = (uint8_t)rows;
  if (cols >= 40 && cols <= 132) s.screenCols = (uint8_t)cols;
}
// The screen a fixed bar is drawn on: the caller's own last row and width, the board's 24x80
// model when no line has said otherwise, and never too small to use. One rule for every bar
// (bbs/chat.h paints the chat bar, core/reader.h the pager's).
static size_t termRows(const Session &s) { return s.screenRows >= 12 ? (size_t)s.screenRows : 24; }
static size_t termCols(const Session &s) { return s.screenCols >= 40 ? (size_t)s.screenCols : 80; }

static void write(Session &s, const String &text) {
  String &dst = s.jobs.empty() ? s.pending : s.jobs.back().after;
  dst += text;
  if (dst.length() > 14000) dst.remove(0, dst.length() - 14000);
}
static void say(Session &s, const String &text = "") { write(s, text + "\r\n"); }
static void prompt(Session &s, const String &text) { s.lastPrompt = text; write(s, text); }
static void input(Session &s, const String &bytes);  // bbs/commands.h: a key or a whole line
static void chatNote(Session &s, const String &text);  // bbs/chat.h: a line above the chat prompt
// C7: a line that arrives on its own (a page, a SysOp message, the idle warning) goes on a line of
// its own, and the prompt and what the caller had typed are drawn again under it. A chat screen is
// drawn as a whole page, so there the line goes above the prompt instead of onto the screen.
static void timedLine(Session &s, const String &text) {
  if (s.state == CHAT) { chatNote(s, text); return; }
  write(s, "\r\n" + text + "\r\n");
  if (s.state == READER || s.state == FILE_IMAGE || s.state == FILE_MUSIC || s.state == GOODBYE || s.state == DEAD || s.reader.playing) return;
  write(s, s.lastPrompt);
  if (s.input.length()) { String shown = s.input; if (s.hideInput) for (size_t i = 0; i < shown.length(); ++i) shown[i] = '*'; write(s, shown); }
}
// What the caller is doing, for WHO and the node monitor. A change is also
// written to the event log, so the SysOp can follow a caller's visit.
static void activity(Session &s, const String &what) {
  if (s.activity == what) return;
  s.activity = what;
  if (s.authenticated && s.user.handle.length()) event("DOING", s.user.handle + " node " + s.node + ": " + what);
}
// Last-read message per area, in /BBS/DATA/STATE/PTR_<user>.DAT as
// "<fallback>|<conference>|c:id,c:id,...". The first two fields are the old
// format: a single high-water mark that still applies to areas not listed.
static uint32_t lastReadIn(const Session &s, uint8_t conference) {
  for (const auto &p : s.readPtrs) if (p.first == conference) return p.second;
  return s.lastRead;
}
static void savePointer(Session &s) {
  if (!sdReady || !s.user.id) return;
  File f = SD_MMC.open((String("/BBS/DATA/STATE/PTR_") + s.user.id + ".DAT").c_str(), FILE_WRITE);
  if (!f) return;
  String areas;
  for (const auto &p : s.readPtrs) { if (areas.length()) areas += ','; areas += String(p.first) + ":" + p.second; }
  f.print(String(s.lastRead) + "|" + s.conference + "|" + areas + "\n");
  f.close();
}
static void markRead(Session &s, uint8_t conference, uint32_t id) {
  for (auto &p : s.readPtrs) if (p.first == conference) { if (msgOrder(id) > msgOrder(p.second)) { p.second = id; savePointer(s); } return; }
  if (msgOrder(id) > msgOrder(s.lastRead)) { s.readPtrs.push_back({conference, id}); savePointer(s); }
}
static void loadPointer(Session &s) {
  if (!sdReady || !s.user.id) return;
  File f = SD_MMC.open((String("/BBS/DATA/STATE/PTR_") + s.user.id + ".DAT").c_str(), FILE_READ);
  if (!f) return;
  String x = f.readStringUntil('\n'); f.close();
  s.lastRead = strtoul(field(x, 0).c_str(), nullptr, 10);
  s.readPtrs.clear();
  String areas = field(x, 2);
  int start = 0;
  while (start < (int)areas.length()) {
    int comma = areas.indexOf(',', start); if (comma < 0) comma = areas.length();
    String item = areas.substring(start, comma);
    int colon = item.indexOf(':');
    if (colon > 0) s.readPtrs.push_back({(uint8_t)item.substring(0, colon).toInt(), (uint32_t)strtoul(item.substring(colon + 1).c_str(), nullptr, 10)});
    start = comma + 1;
  }
}
