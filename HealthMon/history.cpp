// The log and each device's uptime, both kept in the flash so they outlive a restart.
//
// Log (/events.txt), one line per entry, oldest first:  start,end,kind,text
//   kind   2 = alarm, 3 = down (the Status values): a device's failure, the worst seen during it; text = its name
//          10 restart, 11 update, 12 error, 13 info (LogKind): something the board did or ran into; end = start
//   start  when it happened; for a failure, when it was first confirmed (Unix time)
//   end    for a failure, when the device was OK again; 0 = still failing; 1 = the board restarted first ("reset")
// Each start-up adds a line saying why the board started (power, RST, a crash, a planned restart, a new firmware).
// A failure starts when a device that was OK (or not yet checked) is confirmed in alarm or down, and ends when it is
// OK again; alarm <-> down in between is the same failure. At start-up every line still failing becomes "reset": the
// board can't know what happened while it was off. Except after a planned restart (restartPlanned: the Restart button,
// a setting that needs one, an update): a note in the RTC memory lists the failures under way, and those carry on
// (the next check ends them or not). Kept: the last 7 days (at most 200 lines).
//
// Uptime (/uptime.bin): the time between two checks of a device counts as up when the earlier check found it answering
// (OK or alarm), down when it found it down. Gaps longer than CAP_SECS (the board off, the setup hotspot) count as
// neither. Each device has 168 hourly slots (the last 7 days) and 30 daily ones (the last 30 days). The hour under way
// is in RAM and goes to the flash every 10 minutes and when the hour ends; a finished hour is then added to its day.
#include <LittleFS.h>
#include <user_interface.h>
#include <time.h>
#include <functional>
#include "app.h"

static const time_t TIME_VALID = 1700000000;     // earlier = NTP hasn't answered yet
static time_t nowEpoch() {
  time_t t = time(nullptr);
  return t >= TIME_VALID ? t : 0;
}

static uint32_t urlKey(const Device& d) {         // which device a slot or a failure belongs to: FNV-1a of its URL
  uint32_t h = 2166136261u;
  for (char c : d.url) { h ^= (uint8_t)c; h *= 16777619u; }
  return h ? h : 1;
}

static bool failing(Status s) { return s == ST_ALARM || s == ST_DOWN; }

// ================================================================ failure log
static const char*    EVENTS_FILE = "/events.txt";
static const char*    EVENTS_TMP  = "/events.tmp";
static const uint16_t KEEP_EVENTS = 200;
static const uint32_t KEEP_SECS   = 7UL * 86400UL;
static const uint32_t END_RESET   = 1;

struct Open {                                    // a device's failure under way
  uint8_t  worst = 0;                            // 0 = none
  bool     written = false;                      // its line is in the file (needs the time: see historyPoll)
  uint32_t startMs = 0;
  uint32_t start = 0;
  uint32_t key = 0;
  String   name;
};
static Open open_[MAX_DEVICES];

static String eventLine(uint32_t start, uint32_t end, uint8_t kind, const String& name) {
  String n = name;
  n.replace("\n", " ");
  n.replace("\r", " ");
  return String(start) + ',' + end + ',' + kind + ',' + n;
}

static bool parseEvent(const String& l, uint32_t& start, uint32_t& end, uint8_t& worst, String* name) {
  int a = l.indexOf(','), b = a < 0 ? -1 : l.indexOf(',', a + 1), c = b < 0 ? -1 : l.indexOf(',', b + 1);
  if (c < 0) return false;
  start = strtoul(l.substring(0, a).c_str(), nullptr, 10);
  end = strtoul(l.substring(a + 1, b).c_str(), nullptr, 10);
  worst = l.substring(b + 1, c).toInt();
  if (name) *name = l.substring(c + 1);
  return start >= (uint32_t)TIME_VALID;
}

// Whether a line is still worth keeping: still failing, or ended (or started, for "reset") in the last 7 days.
static bool recent(uint32_t start, uint32_t end, time_t now) {
  if (end == 0 || !now) return true;
  uint32_t t = end > END_RESET ? end : start;
  return t + KEEP_SECS >= (uint32_t)now;
}

// Rewrites the log through edit (which may change a line, or empty it to drop it), adds append (if any), and keeps
// only the last KEEP_EVENTS recent lines. The file is small (50 lines), and this runs only when a failure starts,
// gets worse or ends.
static void rewriteEvents(const std::function<void(String&)>& edit, const String& append) {
  time_t now = nowEpoch();
  uint16_t total = 0;
  {
    File in = LittleFS.open(EVENTS_FILE, "r");
    while (in && in.available()) {
      String l = in.readStringUntil('\n');
      uint32_t s, e; uint8_t w;
      edit(l);
      if (parseEvent(l, s, e, w, nullptr) && recent(s, e, now)) total++;
    }
  }
  if (append.length()) total++;
  uint16_t skip = total > KEEP_EVENTS ? total - KEEP_EVENTS : 0;
  File out = LittleFS.open(EVENTS_TMP, "w");
  if (!out) return;
  {
    File in = LittleFS.open(EVENTS_FILE, "r");
    while (in && in.available()) {
      String l = in.readStringUntil('\n');
      uint32_t s, e; uint8_t w;
      edit(l);
      if (!parseEvent(l, s, e, w, nullptr) || !recent(s, e, now)) continue;
      if (skip) { skip--; continue; }
      out.print(l);
      out.print('\n');
    }
  }
  if (append.length() && !skip) { out.print(append); out.print('\n'); }
  out.close();
  LittleFS.remove(EVENTS_FILE);
  LittleFS.rename(EVENTS_TMP, EVENTS_FILE);
}

static void writeOpen(uint8_t i) {               // a new failure's line
  Open& o = open_[i];
  rewriteEvents([](String&) {}, eventLine(o.start, 0, o.worst, o.name));
  o.written = true;
}

static void updateOpen(uint8_t i, uint32_t end) {  // its line again: worse now, or ended
  Open& o = open_[i];
  String want = String(o.start) + ',';
  String name = o.name;
  uint32_t start = o.start;
  uint8_t worst = o.worst;
  rewriteEvents([&](String& l) {
    uint32_t s, e; uint8_t w; String n;
    if (l.startsWith(want) && parseEvent(l, s, e, w, &n) && e == 0 && n == name) l = eventLine(start, end, worst, name);
  }, String());
}

static void closeOpen(uint8_t i) {
  Open& o = open_[i];
  if (!o.worst) return;
  time_t now = nowEpoch();
  if (o.written) {
    updateOpen(i, now ? now : o.start + (millis() - o.startMs) / 1000);
  } else if (now) {                              // began before the time was known, ends now that it is
    o.start = now - (millis() - o.startMs) / 1000;
    rewriteEvents([](String&) {}, eventLine(o.start, now, o.worst, o.name));
  }                                              // else: began and ended before the time was known: not logged
  o = Open();
}

// ================================================================ uptime
static const char*    UPTIME_FILE = "/uptime.bin";
static const uint32_t UP_MAGIC = 0x31505548;     // "HUP1"
static const uint16_t HOURS = 168, DAYS = 30;
static const uint32_t ADDED = 0x80000000u;       // on an hour's stamp: already counted into its day
static const uint32_t FLUSH_MS = 10UL * 60UL * 1000UL;

// Layout: magic, hourStamp[HOURS] (hour number, | ADDED), dayStamp[DAYS] (day number), devKey[MAX_DEVICES] (urlKey),
// then for each device: hUp[HOURS], hSeen[HOURS] (uint16, seconds), dUp[DAYS], dSeen[DAYS] (uint32, seconds).
static const size_t OFF_HSTAMP = 4;
static const size_t OFF_DSTAMP = OFF_HSTAMP + HOURS * 4;
static const size_t OFF_KEYS   = OFF_DSTAMP + DAYS * 4;
static const size_t OFF_DEV    = OFF_KEYS + MAX_DEVICES * 4;
static const size_t DEV_HUP = 0, DEV_HSEEN = HOURS * 2, DEV_DUP = HOURS * 4, DEV_DSEEN = HOURS * 4 + DAYS * 4;
static const size_t DEV_SIZE  = HOURS * 4 + DAYS * 8;
static const size_t UP_SIZE   = OFF_DEV + MAX_DEVICES * DEV_SIZE;

static bool     upReady = false;                 // the file is set up (needs the time)
static uint32_t accHour = 0;                     // the hour the counts below belong to (0 = none yet)
static uint16_t accUp[MAX_DEVICES], accSeen[MAX_DEVICES];
static uint32_t keys[MAX_DEVICES];
static time_t   lastAt[MAX_DEVICES];             // the last check of each device (0 = none since start-up)
static uint32_t flushedAt = 0;

static size_t devOff(uint8_t i, size_t part) { return OFF_DEV + i * DEV_SIZE + part; }

static uint32_t rd32(File& f, size_t off) { uint32_t v = 0; f.seek(off); f.read((uint8_t*)&v, 4); return v; }
static uint16_t rd16(File& f, size_t off) { uint16_t v = 0; f.seek(off); f.read((uint8_t*)&v, 2); return v; }
static void wr32(File& f, size_t off, uint32_t v) { f.seek(off); f.write((const uint8_t*)&v, 4); }
static void wr16(File& f, size_t off, uint16_t v) { f.seek(off); f.write((const uint8_t*)&v, 2); }

static void zero(File& f, size_t off, size_t n) {
  uint8_t z[64] = {0};
  f.seek(off);
  while (n) { size_t k = n < sizeof(z) ? n : sizeof(z); f.write(z, k); n -= k; }
}

// Adds a finished hour (slot s, hour h) to its day, once.
static void addHourToDay(File& f, uint16_t s, uint32_t h) {
  uint32_t d = h / 24, ds = d % DAYS;
  uint32_t have = rd32(f, OFF_DSTAMP + ds * 4);
  if (have < d) {                                // the slot held an older day: it starts again
    for (uint8_t i = 0; i < MAX_DEVICES; i++) { wr32(f, devOff(i, DEV_DUP) + ds * 4, 0); wr32(f, devOff(i, DEV_DSEEN) + ds * 4, 0); }
    wr32(f, OFF_DSTAMP + ds * 4, d);
    have = d;
  }
  if (have == d) {
    for (uint8_t i = 0; i < MAX_DEVICES; i++) {
      size_t u = devOff(i, DEV_DUP) + ds * 4, n = devOff(i, DEV_DSEEN) + ds * 4;
      wr32(f, u, rd32(f, u) + rd16(f, devOff(i, DEV_HUP) + s * 2));
      wr32(f, n, rd32(f, n) + rd16(f, devOff(i, DEV_HSEEN) + s * 2));
    }
  }                                              // (have > d: a newer day took the slot; this hour is too old to count)
  wr32(f, OFF_HSTAMP + s * 4, h | ADDED);
}

// Writes the hour under way to its slot; done = the hour is over, so it is added to its day too.
static void writeHour(File& f, bool done) {
  if (!accHour) return;
  uint16_t s = accHour % HOURS;
  uint32_t old = rd32(f, OFF_HSTAMP + s * 4);
  if (old && !(old & ADDED) && old != accHour) addHourToDay(f, s, old);   // an older hour never counted: count it first
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    wr16(f, devOff(i, DEV_HUP) + s * 2, accUp[i]);
    wr16(f, devOff(i, DEV_HSEEN) + s * 2, accSeen[i]);
  }
  wr32(f, OFF_HSTAMP + s * 4, accHour);
  if (done) addHourToDay(f, s, accHour);
}

static void upInit(time_t now) {
  File f = LittleFS.open(UPTIME_FILE, "r+");
  if (!f || f.size() != UP_SIZE || rd32(f, 0) != UP_MAGIC) {
    if (f) f.close();
    f = LittleFS.open(UPTIME_FILE, "w+");
    if (!f) return;
    zero(f, 0, UP_SIZE);
    wr32(f, 0, UP_MAGIC);
  }
  uint32_t cur = now / 3600;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) keys[i] = rd32(f, OFF_KEYS + i * 4);
  for (uint16_t s = 0; s < HOURS; s++) {
    uint32_t st = rd32(f, OFF_HSTAMP + s * 4);
    if (!st || (st & ADDED)) continue;
    if (st < cur) addHourToDay(f, s, st);        // the board stopped during that hour: count what it had
    else if (st == cur) {                        // restarted within the hour: carry on from where it was
      accHour = st;
      for (uint8_t i = 0; i < MAX_DEVICES; i++) {
        accUp[i] = rd16(f, devOff(i, DEV_HUP) + s * 2);
        accSeen[i] = rd16(f, devOff(i, DEV_HSEEN) + s * 2);
      }
    }
  }
  f.close();
  upReady = true;
  flushedAt = millis();
}

// The device in slot i is another one now (its URL changed, or the list moved): its counts start again.
static void upNewDevice(File& f, uint8_t i, uint32_t key) {
  zero(f, devOff(i, 0), DEV_SIZE);
  wr32(f, OFF_KEYS + i * 4, key);
  keys[i] = key;
  accUp[i] = accSeen[i] = 0;
  lastAt[i] = 0;
}

static void upNoteCheck(uint8_t i, Status before, time_t now) {
  if (!upReady || !now) return;
  uint32_t key = urlKey(cfg.dev[i]);
  uint32_t hour = now / 3600;
  bool newDevice = key != keys[i], newHour = accHour && hour != accHour;
  if (newDevice || newHour || !accHour) {
    File f = LittleFS.open(UPTIME_FILE, "r+");
    if (!f) return;
    if (newHour) {
      writeHour(f, true);
      for (uint8_t k = 0; k < MAX_DEVICES; k++) accUp[k] = accSeen[k] = 0;
      flushedAt = millis();
    }
    accHour = hour;
    if (newDevice) upNewDevice(f, i, key);
  }
  // The time since this device's last check belongs to what that check found. It all goes to the hour now under
  // way, even the part before the hour began: a few seconds at most.
  uint32_t cap = 3UL * cfg.checkEverySec + 300;
  if (lastAt[i] && now > lastAt[i] && (uint32_t)(now - lastAt[i]) <= cap && before != ST_UNKNOWN) {
    uint32_t dt = now - lastAt[i];
    accSeen[i] = accSeen[i] + dt > 65535 ? 65535 : accSeen[i] + dt;
    if (before != ST_DOWN) accUp[i] = accUp[i] + dt > 65535 ? 65535 : accUp[i] + dt;
  }
  lastAt[i] = now;
}

// ================================================================ other log entries
static const uint8_t MAX_PENDING = 8;
struct Pending { uint32_t ms; uint8_t kind; String text; };
static Pending pending[MAX_PENDING];             // entries from before the internet time was known
static uint8_t pendingCount = 0;

void logEvent(LogKind kind, const String& text) {
  Serial.printf_P(PSTR("log: %s\n"), text.c_str());
  time_t now = nowEpoch();
  if (now) rewriteEvents([](String&) {}, eventLine(now, now, kind, text));
  else if (pendingCount < MAX_PENDING) pending[pendingCount++] = {millis(), kind, text};
}

static void writePending(time_t now) {
  for (uint8_t i = 0; i < pendingCount; i++) {
    uint32_t t = now - (millis() - pending[i].ms) / 1000;
    rewriteEvents([](String&) {}, eventLine(t, t, pending[i].kind, pending[i].text));
    pending[i] = Pending();
  }
  pendingCount = 0;
}

// ================================================================ planned restarts
// In 4-byte blocks of the RTC user memory (it survives a restart, not a power cut). 0-31: the boot loader's; 32-57:
// the sign-ins (portal.cpp); 64-71: the RST note (button.cpp).
static const uint32_t PLAN_BLOCK = 80;
static const uint32_t PLAN_MAGIC_OLD = 0x484D5031;   // "HMP1", 3.2.2: no reason kept
static const uint32_t PLAN_MAGIC = 0x484D5032;       // "HMP2"
struct PlanNote {
  uint32_t magic;
  uint32_t start[MAX_DEVICES];                   // each slot's failure under way (its line's start); 0 = none
  uint32_t key[MAX_DEVICES];
  uint32_t check;                                // (HMP1 ended here)
  uint32_t why;                                  // RestartWhy
  uint32_t check2;
};

static uint32_t planCheck(const PlanNote& p) {
  uint32_t h = 0x9E3779B9u ^ p.magic;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) h = (h ^ p.start[i]) * 16777619u ^ p.key[i];
  return h;
}
static uint32_t planCheck2(const PlanNote& p) { return (p.check ^ p.why) * 2654435761u + 0x51ED27u; }

void restartPlanned(RestartWhy why) {
  historyFlush();
  PlanNote p = {};
  p.magic = PLAN_MAGIC;
  if (why != WHY_HOTSPOT)
    for (uint8_t i = 0; i < MAX_DEVICES; i++)
      if (open_[i].worst && open_[i].written) { p.start[i] = open_[i].start; p.key[i] = open_[i].key; }
  p.check = planCheck(p);
  p.why = why;
  p.check2 = planCheck2(p);
  ESP.rtcUserMemoryWrite(PLAN_BLOCK, (uint32_t*)&p, sizeof(p));
  delay(100);                                    // the serial port's last words
  ESP.restart();
  while (true) delay(100);
}

// The note, if the board is starting from a planned restart; it is used once.
static bool takePlanNote(PlanNote& p) {
  bool ok = ESP.rtcUserMemoryRead(PLAN_BLOCK, (uint32_t*)&p, sizeof(p)) && p.check == planCheck(p) &&
            ((p.magic == PLAN_MAGIC && p.check2 == planCheck2(p)) || p.magic == PLAN_MAGIC_OLD);
  if (ok && p.magic == PLAN_MAGIC_OLD) p.why = WHY_UNKNOWN;
  uint32_t zero[sizeof(PlanNote) / 4] = {0};
  ESP.rtcUserMemoryWrite(PLAN_BLOCK, zero, sizeof(zero));
  return ok && ESP.getResetInfoPtr()->reason == REASON_SOFT_RESTART;   // not a crash or a power cut since
}

// Why the board is starting, for the log. The firmware it ran before is kept in /fw.txt.
static void logStart(bool planned, uint8_t why) {
  String before;
  File f = LittleFS.open("/fw.txt", "r");
  if (f) { before = f.readStringUntil('\n'); before.trim(); f.close(); }
  if (before != FW_VERSION) {
    f = LittleFS.open("/fw.txt", "w");
    if (f) { f.print(FW_VERSION "\n"); f.close(); }
    String change = before.length() ? before + F(" → " FW_VERSION) : String(F(FW_VERSION));
    String how = !planned ? F("flashed by USB") : why == WHY_UPLOAD ? F("uploaded on the page") : F("installed from GitHub");
    logEvent(LOG_UPDATE, String(F("Firmware ")) + change + F(", ") + how);
    return;
  }
  if (planned) {
    static const char* const WHY[] = {"by the firmware", "from the page (Restart)", "from the serial menu",
                                      "to use a new setting", "after an update", "after a firmware upload",
                                      "after the radio test", "from the setup hotspot, back to monitoring"};
    logEvent(LOG_RESTART, String(F("Restarted ")) + WHY[why < 8 ? why : 0]);
    return;
  }
  const rst_info* r = ESP.getResetInfoPtr();
  switch (r->reason) {
    case REASON_DEFAULT_RST:     logEvent(LOG_RESTART, F("Powered on (plugged in, or after a power cut)")); break;
    case REASON_EXT_SYS_RST:     logEvent(LOG_RESTART, F("Restarted by the RST button (or the USB port)")); break;
    case REASON_EXCEPTION_RST:   logEvent(LOG_ERROR, String(F("Crashed (exception ")) + r->exccause + F(") and restarted")); break;
    case REASON_WDT_RST:
    case REASON_SOFT_WDT_RST:    logEvent(LOG_ERROR, F("Froze (watchdog) and restarted")); break;
    case REASON_SOFT_RESTART:    logEvent(LOG_RESTART, F("Restarted by the firmware")); break;
    default:                     logEvent(LOG_RESTART, String(F("Started (")) + ESP.getResetReason() + ")"); break;
  }
}

// ================================================================ the rest of the firmware calls these
void historyBegin() {
  // The board just started: no failure can still be known to be going on, unless it restarted on purpose a moment
  // ago and noted which ones were (those carry on).
  PlanNote p;
  bool planned = takePlanNote(p);
  if (planned) Serial.println(F("history: planned restart, failures under way carry on"));
  rewriteEvents([&](String& l) {
    uint32_t s, e; uint8_t w; String n;
    if (!parseEvent(l, s, e, w, &n) || e != 0 || !failing((Status)w)) return;
    for (uint8_t i = 0; planned && i < MAX_DEVICES; i++) {
      if (p.start[i] != s || !p.key[i]) continue;
      Open& o = open_[i];
      o.worst = w;
      o.written = true;
      o.start = s;
      o.startMs = millis();
      o.key = p.key[i];
      o.name = n;
      return;
    }
    l = eventLine(s, END_RESET, w, n);
  }, String());
  logStart(planned, planned ? (uint8_t)p.why : (uint8_t)WHY_UNKNOWN);
}

// startedMs: when this check's first try began (a failure is dated from it, not from the retries that confirmed it).
void historyNoteCheck(uint8_t i, Status before, Status now, uint32_t startedMs) {
  time_t t = nowEpoch();
  upNoteCheck(i, before, t);
  Open& o = open_[i];
  uint32_t key = urlKey(cfg.dev[i]);
  if (o.worst && o.key != key) closeOpen(i);    // another device in this slot now: the old one's failure ends here
  if (failing(now)) {
    if (!o.worst) {
      o.worst = now;
      o.startMs = startedMs;
      o.start = t ? t - (millis() - startedMs) / 1000 : 0;
      o.key = key;
      o.name = cfg.dev[i].name;
      if (t) writeOpen(i);
    } else if (now > o.worst) {                  // alarm -> down
      o.worst = now;
      if (o.written) updateOpen(i, 0);
    }
  } else if (now == ST_OK) {
    closeOpen(i);
  }
}

void historyIdle(uint8_t i) {                    // a device switched off or removed: its failure ends
  closeOpen(i);
  lastAt[i] = 0;
}

void historyFlush() {                            // before a planned restart, and every 10 minutes
  if (!upReady || !accHour) return;
  File f = LittleFS.open(UPTIME_FILE, "r+");
  if (f) writeHour(f, false);
  flushedAt = millis();
}

void historyPoll() {
  time_t now = nowEpoch();
  if (!now) return;
  if (!upReady) upInit(now);
  if (pendingCount) writePending(now);
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {    // failures that began before the time was known
    Open& o = open_[i];
    if (o.worst && !o.written) {
      o.start = now - (millis() - o.startMs) / 1000;
      writeOpen(i);
    }
  }
  if (millis() - flushedAt >= FLUSH_MS) historyFlush();
}

// ---------------------------------------------------------------- for the settings page
// Up and seen seconds of device i over the last 24 h, 7 days and 30 days, the hour under way included.
static void uptimeOf(File& f, uint8_t i, const uint32_t* hs, const uint32_t* dsStamp, uint32_t cur, uint32_t up[3], uint32_t seen[3]) {
  static const uint32_t SPAN[3] = {24, 24 * 7, 24 * 30};
  for (uint8_t w = 0; w < 3; w++) up[w] = seen[w] = 0;
  auto add = [&](uint32_t hour, uint32_t u, uint32_t n, bool inDays) {
    if (hour > cur) return;
    uint32_t age = cur - hour;
    for (uint8_t w = 0; w < 3; w++) {
      if (w == 2 && inDays) continue;            // already in a daily slot
      if (age < SPAN[w]) { up[w] += u; seen[w] += n; }
    }
  };
  if (keys[i] != urlKey(cfg.dev[i])) return;     // not checked since its URL changed
  uint16_t* hu = (uint16_t*)malloc(HOURS * 4);   // hUp and hSeen, read in one go
  if (!hu) return;
  f.seek(devOff(i, DEV_HUP));
  f.read((uint8_t*)hu, HOURS * 4);
  for (uint16_t s = 0; s < HOURS; s++) {
    uint32_t h = hs[s] & ~ADDED;
    if (!h || h == accHour) continue;            // the hour under way: from RAM below
    add(h, hu[s], hu[HOURS + s], hs[s] & ADDED);
  }
  free(hu);
  if (accHour) add(accHour, accUp[i], accSeen[i], false);
  uint32_t today = cur / 24;
  uint32_t dd[DAYS * 2];                          // dUp and dSeen
  f.seek(devOff(i, DEV_DUP));
  f.read((uint8_t*)dd, sizeof(dd));
  for (uint16_t d = 0; d < DAYS; d++) {
    uint32_t day = dsStamp[d];
    if (!day || day > today || today - day >= DAYS) continue;
    up[2] += dd[d];
    seen[2] += dd[DAYS + d];
  }
}

static String pct(uint32_t up, uint32_t seen) {  // in hundredths of a percent; null = no data
  return seen ? String((uint32_t)((uint64_t)up * 10000ULL / seen)) : String(F("null"));
}

void historyJson(const std::function<void(const String&)>& out) {
  time_t now = nowEpoch();
  out(String(F("{\"ok\":true,\"now\":")) + (uint32_t)now + F(",\"events\":["));
  bool first = true;
  File in = LittleFS.open(EVENTS_FILE, "r");
  while (in && in.available()) {
    String l = in.readStringUntil('\n');
    uint32_t s, e; uint8_t w; String n;
    if (!parseEvent(l, s, e, w, &n) || !recent(s, e, now)) continue;
    String j = first ? String('{') : String(F(",{"));
    first = false;
    static const char* const KIND[] = {"restart", "update", "error", "info"};
    j += F("\"text\":");
    j += jsonString(n);
    j += F(",\"kind\":\"");
    j += failing((Status)w) ? statusName((Status)w) : w >= LOG_RESTART && w <= LOG_INFO ? KIND[w - LOG_RESTART] : "info";
    j += F("\",\"start\":");
    j += s;
    j += F(",\"end\":");
    j += e == 0 ? String(F("null")) : e == END_RESET ? String(F("\"reset\"")) : String(e);
    j += '}';
    out(j);
  }
  if (in) in.close();
  out(F("],\"uptime\":["));
  File f = upReady ? LittleFS.open(UPTIME_FILE, "r") : File();
  uint32_t* hs = f ? (uint32_t*)malloc(HOURS * 4) : nullptr;
  uint32_t ds[DAYS] = {0};
  if (hs) {
    f.seek(OFF_HSTAMP);
    f.read((uint8_t*)hs, HOURS * 4);
    f.seek(OFF_DSTAMP);
    f.read((uint8_t*)ds, sizeof(ds));
  }
  first = true;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (d.url.isEmpty()) continue;
    uint32_t up[3] = {0}, seen[3] = {0};
    if (hs && now) uptimeOf(f, i, hs, ds, now / 3600, up, seen);
    String j = first ? String('{') : String(F(",{"));
    first = false;
    j += F("\"name\":");
    j += jsonString(d.name);
    j += F(",\"on\":");
    j += d.enabled ? F("true") : F("false");
    j += F(",\"d1\":");
    j += pct(up[0], seen[0]);
    j += F(",\"d7\":");
    j += pct(up[1], seen[1]);
    j += F(",\"d30\":");
    j += pct(up[2], seen[2]);
    j += '}';
    out(j);
  }
  if (hs) free(hs);
  if (f) f.close();
  out(F("]}"));
}

void historyClear() {                            // factory reset
  LittleFS.remove(EVENTS_FILE);
  LittleFS.remove(UPTIME_FILE);
  for (uint8_t i = 0; i < MAX_DEVICES; i++) { open_[i] = Open(); accUp[i] = accSeen[i] = 0; lastAt[i] = 0; keys[i] = 0; }
  for (uint8_t i = 0; i < pendingCount; i++) pending[i] = Pending();
  pendingCount = 0;
  accHour = 0;
  upReady = false;
}
