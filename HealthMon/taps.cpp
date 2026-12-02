// Tapping the box, and silencing the errors it shows.
//
// The sensor is a vibration switch module: an SW-18010P spring switch and an LM393 comparator, pins VCC, AO, DO and
// GND in that order, run on 3.3 V. DO changes state, many times, whenever the box is knocked. AO isn't used: the spring
// is a switch, so AO only flips between two levels, and reading it often enough would upset the Wi-Fi.
//
//   Soldered D1 mini: the module's pins go into the D1 mini's D7 (AO), D6 (DO) and D5 (GND) holes, and its VCC leg,
//   cut away from the D8 hole, is wired to the 3V3 hole next to it. The firmware switches the module on by driving D5
//   to 0 V. D8 is never connected or driven: it must be low when the chip starts, and with VCC on D8 it wasn't. While
//   the chip is in reset its pull-ups on D5-D7 fed the module, which raised D8, so every RST press or USB reset hung
//   the board in its "waiting for host" mode (boot mode 7).
//   Wired: VCC to 3V3, GND to G, DO to D1 (D5-D7 drive the display there).
//
// A knock is a burst of changes on DO, ended by 50 ms of stillness. The harder the knock, the longer the spring rings
// and the more changes the burst has: that number is its strength. A burst counts as a tap when it has at least
// cfg.tapMin changes (set on the page, which shows each burst live) and starts at least 150 ms after the last tap.
// The module's trimmer is set once, as sensitive as it goes without its DO LED flickering at rest.
// 0.7 s after the last tap, the count is final:
//
//   1 tap    scroll the devices in alarm or down: "2 errs   1- Name   2- Name   end"
//   2 taps   scroll the IP address
//   3 taps   silence the devices failing now for cfg.quietMin minutes: the display shows them as fine, with the
//            bottom-right LED lit. Another device failing shows at once. By the rules in the settings, a silenced
//            device also shows again when it gets worse (alarm -> down), or when it recovers and then fails again.
//
// The silence is kept in /silence.txt (cfg.quietKeep) with its end in internet time, so a restart doesn't undo it.
#include <LittleFS.h>
#include <time.h>
#include "app.h"

static const time_t   TIME_VALID = 1700000000;   // earlier = NTP hasn't answered yet
static const uint32_t STILL_US   = 50000;        // DO still this long before a new tap can start
static const uint32_t APART_US   = 150000;       // taps start at least this far apart
static const uint32_t END_US     = 700000;       // no tap for this long: the count is final
static const uint32_t SETTLE_MS  = 500;          // after powering the sensor: its own start-up isn't a tap
static const uint32_t FILE_WAIT_MS = 10UL * 60UL * 1000UL;   // a kept silence with no internet time after this: dropped
static const char*    QUIET_FILE = "/silence.txt";

// ---------------------------------------------------------------- the sensor
static int8_t pinDo = -1;                        // -1 = not listening
static uint32_t armedAt = 0;
static uint8_t lastCount = 0;
static uint32_t lastCountAt = 0;
bool tapLog = false;
static uint32_t calibUntil = 0;                  // millis(); 0 = not calibrating
static const uint32_t CALIB_MS = 120000;

void tapCalibrate(bool on) {
  calibUntil = on ? millis() + CALIB_MS : 0;
  if (on && !calibUntil) calibUntil = 1;
}

bool tapCalibrating() {
  if (calibUntil && (int32_t)(calibUntil - millis()) <= 0) calibUntil = 0;
  return calibUntil != 0;
}

// Kept by the interrupt (times in micros()).
struct RawBurst { uint16_t edges; uint16_t ms; uint32_t endUs; uint8_t verdict; };
static const uint8_t RING = 8;
static volatile RawBurst ring[RING];
static volatile uint32_t ringSeq = 0;            // bursts closed so far; the newest is ring[(ringSeq - 1) % RING]
static volatile uint16_t burstEdges = 0;         // changes in the burst under way (0 = none)
static volatile uint32_t burstStart = 0, edgeAt = 0;
static volatile uint32_t tapAt = 0, tapEndUs = 0;   // start and end of the last burst that counted
static volatile uint16_t minEdges = 1;
static volatile uint8_t taps = 0;

// The burst under way is over: judge it. Runs in the interrupt, or with interrupts off.
IRAM_ATTR static void closeBurst() {
  uint16_t e = burstEdges;
  uint32_t ms = (edgeAt - burstStart) / 1000;
  uint8_t verdict = e < minEdges ? TAP_WEAK : (burstStart - tapAt < APART_US) ? TAP_SOON : TAP_COUNTED;
  if (verdict == TAP_COUNTED) {
    if (taps < 9) taps++;
    tapAt = burstStart;
    tapEndUs = edgeAt;
  }
  volatile RawBurst& b = ring[ringSeq % RING];
  b.edges = e;
  b.ms = ms > 65535 ? 65535 : ms;
  b.endUs = edgeAt;
  b.verdict = verdict;
  ringSeq = ringSeq + 1;
  burstEdges = 0;
}

IRAM_ATTR static void tapIsr() {
  uint32_t now = micros();
  if (burstEdges && now - edgeAt >= STILL_US) closeBurst();
  if (!burstEdges) burstStart = now;
  if (burstEdges < 65535) burstEdges = burstEdges + 1;
  edgeAt = now;
}

// The last bursts, copied out of the ring with the time they ended in millis().
static TapBurst hist[RING];
static uint8_t histCount = 0;
static uint32_t seenSeq = 0;

static void noteBursts() {
  while (true) {
    noInterrupts();
    uint32_t seq = ringSeq;
    if (seenSeq == seq) { interrupts(); return; }
    if (seq - seenSeq > RING) seenSeq = seq - RING;
    const volatile RawBurst& r = ring[seenSeq % RING];
    TapBurst b;
    b.edges = r.edges;
    b.ms = r.ms;
    b.verdict = r.verdict;
    b.at = millis() - (micros() - r.endUs) / 1000;
    b.seq = seenSeq;
    seenSeq++;
    interrupts();
    if (millis() - armedAt < SETTLE_MS) continue;  // the sensor's own power-up
    memmove(hist + 1, hist, sizeof(TapBurst) * (RING - 1));
    hist[0] = b;
    if (histCount < RING) histCount++;
    if (tapLog)
      Serial.printf_P(PSTR("\n[tap] burst: %u changes, %u ms -> %s\n"), b.edges, b.ms,
                    b.verdict == TAP_COUNTED ? "tap" : b.verdict == TAP_WEAK ? "too weak" : "too soon after the last tap");
  }
}

uint8_t tapRecent(TapBurst out[], uint8_t max) {
  uint8_t n = histCount < max ? histCount : max;
  memcpy(out, hist, sizeof(TapBurst) * n);
  return n;
}

String tapPinsText() {
  return cfg.wiring == WIRING_WIRED ? F("VCC to 3V3, GND to G, DO to D1")
                                    : F("AO in D7, DO in D6, GND in D5, and VCC wired to 3V3 (not in D8)");
}

void tapApply() {
  if (pinDo >= 0) {
    detachInterrupt(digitalPinToInterrupt(pinDo));
    pinDo = -1;
  }
  if (cfg.wiring != WIRING_WIRED) pinMode(D5, INPUT);   // soldered: the module has no ground (off) unless in use
  noInterrupts();
  taps = 0;
  burstEdges = 0;
  minEdges = cfg.tapMin;
  interrupts();
  if (!cfg.tapOn) return;
  if (cfg.wiring == WIRING_WIRED) {
    pinDo = D1;
  } else {
    digitalWrite(D5, LOW);                       // the module's ground: on
    pinMode(D5, OUTPUT);
    pinMode(D7, INPUT);                          // AO: not used
    pinDo = D6;
  }
  pinMode(pinDo, INPUT_PULLUP);                  // without a module the pin rests high: no false taps
  armedAt = millis();
  attachInterrupt(digitalPinToInterrupt(pinDo), tapIsr, CHANGE);
}

void tapQuiet(bool on) {
  if (pinDo < 0) return;
  if (on) detachInterrupt(digitalPinToInterrupt(pinDo));
  else attachInterrupt(digitalPinToInterrupt(pinDo), tapIsr, CHANGE);
}

uint8_t tapLastCount() { return lastCount; }
uint32_t tapLastAgoSec() { return lastCount ? (millis() - lastCountAt) / 1000 : 0; }

// ---------------------------------------------------------------- the error list
static bool failing(Status s) { return s == ST_ALARM || s == ST_DOWN; }

String errorsText() {
  String items;
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (!d.enabled || d.url.isEmpty() || !failing(lastStatus[i])) continue;
    n++;
    items += String(F("   ")) + String(n) + "- " + d.name;
    if (silenceHides(i, lastStatus[i])) items += F(" (silenced)");
  }
  return String(n) + (n == 1 ? " err" : " errs") + items + "   end";
}

void showErrors() {
  String t = errorsText();
  Serial.printf_P(PSTR("\n[display] showing %s\n"), t.c_str());
  displayScroll(t);
}

// ---------------------------------------------------------------- silence
static Status quietAs[MAX_DEVICES];              // ST_UNKNOWN = not silenced; else how it was failing when silenced
static bool quietOn = false;
static bool fromFile = false;                    // kept from before a restart: its end is only known in internet time
static uint32_t quietEndMs = 0;                  // millis() at its end (not fromFile)
static time_t quietUntil = 0;                    // its end in internet time; 0 = not known
static bool quietSaved = false;                  // written to the file with its end in internet time

static time_t nowEpoch() {
  time_t t = time(nullptr);
  return t >= TIME_VALID ? t : 0;
}

static void quietSave() {
  quietSaved = false;
  if (!quietOn || !cfg.quietKeep || !quietUntil) { LittleFS.remove(QUIET_FILE); return; }
  File f = LittleFS.open(QUIET_FILE, "w");
  if (!f) return;
  f.printf("until=%lld\n", (long long)quietUntil);
  for (uint8_t i = 0; i < MAX_DEVICES; i++)
    if (quietAs[i] != ST_UNKNOWN) f.printf("dev%u=%d\n", i, (int)quietAs[i]);
  f.close();
  quietSaved = true;
}

static void quietStop() {
  quietOn = false;
  fromFile = false;
  quietUntil = 0;
  for (auto& q : quietAs) q = ST_UNKNOWN;
  quietSave();
  refreshOverall();
}

static void forget(uint8_t i, const char* why) {
  quietAs[i] = ST_UNKNOWN;
  Serial.printf_P(PSTR("\n[silence] %s shows again: %s\n"), cfg.dev[i].name.c_str(), why);
  for (auto q : quietAs) if (q != ST_UNKNOWN) { quietSave(); return; }
  Serial.println(F("[silence] nothing left silenced"));
  quietStop();
}

uint8_t silenceStart() {
  uint8_t n = 0;
  Status next[MAX_DEVICES];
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    next[i] = (d.enabled && d.url.length() && failing(lastStatus[i])) ? lastStatus[i] : ST_UNKNOWN;
    if (next[i] != ST_UNKNOWN) n++;
  }
  if (!n) return 0;
  memcpy(quietAs, next, sizeof(quietAs));
  quietOn = true;
  fromFile = false;
  quietEndMs = millis() + cfg.quietMin * 60000UL;
  time_t t = nowEpoch();
  quietUntil = t ? t + cfg.quietMin * 60L : 0;
  quietSave();
  refreshOverall();
  Serial.printf_P(PSTR("\n[silence] %u device%s silenced for %u min\n"), n, n == 1 ? "" : "s", cfg.quietMin);
  return n;
}

void silenceEnd() {
  if (quietOn) Serial.println(F("\n[silence] ended"));
  quietStop();
}

void silenceSaveSetting() { quietSave(); }

void silenceLoad() {
  for (auto& q : quietAs) q = ST_UNKNOWN;
  if (!cfg.quietKeep) { LittleFS.remove(QUIET_FILE); return; }
  File f = LittleFS.open(QUIET_FILE, "r");
  if (!f) return;
  uint8_t n = 0;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    int eq = line.indexOf('=');
    if (eq <= 0) continue;
    String k = line.substring(0, eq);
    long v = line.substring(eq + 1).toInt();
    if (k == "until") quietUntil = v;
    else if (k.startsWith("dev")) {
      int i = k.substring(3).toInt();
      if (i >= 0 && i < MAX_DEVICES && (v == ST_ALARM || v == ST_DOWN)) { quietAs[i] = (Status)v; n++; }
    }
  }
  f.close();
  if (!n || quietUntil < TIME_VALID) { quietStop(); return; }
  quietOn = fromFile = quietSaved = true;
  Serial.printf_P(PSTR("Silence kept from before the restart: %u device%s\n"), n, n == 1 ? "" : "s");
}

void silenceAfterCheck(uint8_t i, Status s) {
  if (!quietOn || quietAs[i] == ST_UNKNOWN) return;
  if (s == ST_OK && cfg.quietRecover) forget(i, "it recovered");
  else if (s == ST_DOWN && quietAs[i] == ST_ALARM && cfg.quietWorse) forget(i, "it went from alarm to down");
}

bool silenceHides(uint8_t i, Status s) { return quietOn && quietAs[i] != ST_UNKNOWN && failing(s); }
bool silenceActive() { return quietOn; }

uint8_t silenceHidingCount() {
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAX_DEVICES; i++)
    if (cfg.dev[i].enabled && cfg.dev[i].url.length() && silenceHides(i, lastStatus[i])) n++;
  return n;
}

uint32_t silenceLeftSec() {
  if (!quietOn) return 0;
  if (!fromFile) { int32_t ms = quietEndMs - millis(); return ms > 0 ? (ms + 999) / 1000 : 0; }
  time_t t = nowEpoch();
  return t && quietUntil > t ? quietUntil - t : 0;
}

String silenceUntilText() {
  time_t t = nowEpoch();
  if (!quietOn || !t) return String();
  time_t end = fromFile ? quietUntil : t + silenceLeftSec();
  struct tm lt;
  localtime_r(&end, &lt);
  char b[8];
  strftime(b, sizeof(b), "%H:%M", &lt);
  return b;
}

static void silenceTick() {
  if (!quietOn) return;
  bool over;
  if (!fromFile) over = (int32_t)(millis() - quietEndMs) >= 0;
  else if (nowEpoch()) over = nowEpoch() >= quietUntil;
  else over = millis() > FILE_WAIT_MS;           // no internet time after a restart: it can't tell, so it ends
  if (over) {
    Serial.println(F("\n[silence] time is up: every error shows again"));
    quietStop();
    return;
  }
  if (!fromFile && !quietSaved && cfg.quietKeep && nowEpoch()) {   // started before the time was known
    quietUntil = nowEpoch() + silenceLeftSec();
    quietSave();
  }
}

// ---------------------------------------------------------------- what the taps do
static void silenceByTaps() {
  uint8_t n = silenceStart();
  if (!n) { showErrors(); return; }               // nothing failing: "0 errs   end"
  String until = silenceUntilText();
  String t = String(n) + " silenced " + (until.length() ? String(F("till ")) + until : String(F("for ")) + String(cfg.quietMin) + " min");
  Serial.printf_P(PSTR("[display] showing %s\n"), t.c_str());
  displayScroll(t);
}

void tapPoll() {
  silenceTick();
  if (pinDo < 0) return;
  noInterrupts();
  uint32_t now = micros();
  if (burstEdges && now - edgeAt >= STILL_US) closeBurst();   // the last burst has no later change to end it
  uint8_t n = taps;
  bool over = n && !burstEdges && now - tapEndUs >= END_US;
  if (over) taps = 0;
  interrupts();
  noteBursts();
  if (!over) return;
  if (millis() - armedAt < SETTLE_MS) return;      // the sensor's own power-up
  if (tapCalibrating()) return;                    // the settings page is measuring knocks: they do nothing
  lastCount = n;
  lastCountAt = millis();
  Serial.printf_P(PSTR("\n[tap] %u tap%s\n"), n, n == 1 ? "" : "s");
  switch (n) {
    case 1: showErrors(); break;
    case 2: showIp(); break;
    case 3: silenceByTaps(); break;
    default: displayScroll("?"); break;            // not a command: a question mark rolls by
  }
}
