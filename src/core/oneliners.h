#pragma once
// The one-liner wall: /BBS/DATA/MSGS/ONELINERS.DAT, the last lines callers
// leave (oneliners= in SYSTEM.INI, default 10, 0 turns the wall off). One
// record per line, oldest first: id|when|handle|text.
//
// Unlike MESSAGES.DAT the file is small enough to rewrite whole (putLines):
// the SysOp can also edit it on a PC and a RELOAD picks it up like the rest
// of the card. The date and the handle stay in the record and off the
// caller's screen: the handle is what says whose line may be killed, and the
// SysOp's confirm question names the author; the date is for the event log.
// Text is kept at ONELINER_TEXT_MAX characters (cut on load and at entry),
// so a wall row - position number plus text - never reaches column 80.
// The screens are in bbs/oneliners.h.
// Part of the single TinyBBS translation unit: included in order from main.cpp.

static constexpr const char *ONELINER_FILE = "/BBS/DATA/MSGS/ONELINERS.DAT";
static constexpr uint16_t ONELINER_TEXT_MAX = 73;  // 2 indent + 2 number + 2 spaces + 73 = 79 columns
static uint8_t onelinerCap = 10;  // oneliners= in SYSTEM.INI, set by loadSettings()

struct Oneliner {
  uint32_t id = 0;
  String when, handle, text;
};
static std::vector<Oneliner> oneliners;

static bool parseOneliner(const String &raw, Oneliner &o) {
  // println() ends each line with CRLF: the CR would stick to the text.
  String line = raw;
  while (line.endsWith("\r")) line.remove(line.length() - 1);
  o = Oneliner();
  o.id = strtoul(field(line, 0).c_str(), nullptr, 10);
  o.when = dec(field(line, 1));
  o.handle = dec(field(line, 2));
  o.text = dec(field(line, 3));
  if (o.text.length() > ONELINER_TEXT_MAX) o.text = o.text.substring(0, ONELINER_TEXT_MAX);  // a hand-edited card line
  while (o.text.length() && o.text[0] == ' ') o.text.remove(0);
  while (o.text.length() && o.text[o.text.length() - 1] == ' ') o.text.remove(o.text.length() - 1);
  return o.id > 0 && o.handle.length() && o.text.length();
}
static String onelinerLine(const Oneliner &o) {
  return String(o.id) + "|" + enc(o.when) + "|" + enc(o.handle) + "|" + enc(o.text);
}
// From loadSettings(), at boot and on RELOAD. Lines that do not read are
// skipped and named in the event log; a card longer than the cap keeps its
// newest lines. Returns a one-line summary for the SysOp.
static String loadOneliners() {
  oneliners.clear();
  File f = sdReady ? SD_MMC.open(ONELINER_FILE, FILE_READ) : File();
  if (!f) return String(onelinerCap ? "empty" : "off");
  unsigned skipped = 0;
  while (f.available()) {
    String raw = f.readStringUntil('\n');
    Oneliner o;
    if (parseOneliner(raw, o)) oneliners.push_back(o);
    else if (raw.length()) { if (skipped < 3) event("ONELINER_SKIP", raw.substring(0, 60)); skipped++; }
  }
  f.close();
  while (oneliners.size() > onelinerCap) oneliners.erase(oneliners.begin());
  String out = onelinerCap ? String((unsigned)oneliners.size()) + " kept" : String("off");
  if (skipped) out += " (" + String(skipped) + " bad lines skipped, see the event log)";
  return out;
}
static bool saveOnelinerTable(const std::vector<Oneliner> &table) {
  std::vector<String> lines;
  for (const auto &o : table) lines.push_back(onelinerLine(o));
  return putLines(ONELINER_FILE, lines);
}
// A new line goes to the end of the wall; past the cap the oldest is pushed
// off. The RAM table adopts the new line only when the card took it. The id
// counts above the lines still on the wall, so the event log can tell a
// fresh line from an old one it follows.
static bool onelinerAdd(const String &handle, const String &text, Oneliner &made) {
  uint32_t high = 0;
  for (const auto &o : oneliners) high = max(high, o.id);
  made.id = high + 1; made.when = nowText(); made.handle = handle;
  made.text = text.length() > ONELINER_TEXT_MAX ? text.substring(0, ONELINER_TEXT_MAX) : text;
  std::vector<Oneliner> next = oneliners;
  next.push_back(made);
  while (next.size() > onelinerCap) next.erase(next.begin());
  if (!saveOnelinerTable(next)) return false;
  oneliners = next;
  return true;
}
// slot: the 1-based position shown on the wall. `gone` comes back with the
// killed line for the notice and the event log.
static bool onelinerKill(uint8_t slot, Oneliner &gone) {
  if (!slot || slot > oneliners.size()) return false;
  std::vector<Oneliner> next = oneliners;
  gone = next[slot - 1];
  next.erase(next.begin() + slot - 1);
  if (!saveOnelinerTable(next)) return false;
  oneliners = next;
  return true;
}
