// The board's buttons.
//
// RST (every board) restarts the ESP8266, so its presses are told apart at the next start-up, from a note kept in the
// RTC memory (it survives a reset, not a power cut):
//
//   pressed once        the board starts normally and scrolls its IP address once it's on Wi-Fi
//   pressed twice       the second press within the start-up window (the display shows 1): the setup hotspot opens
//   held 10 to 20 s     the display flashes an X for 8 s; pressing RST once more then does a factory reset
//
// While RST is held the chip is stopped, so it can't time the hold itself. Instead the internet time is noted every
// 0.2 s, and after the next start-up, once the time is known again, the gap is the hold. That only works when the board
// had internet time before the press and gets it back after it; otherwise the hold counts as one press.
// A USB flash also stops the program for 10-20 s and ends with a reset on the RST line. So a gap after a firmware
// change is never a hold, and a hold still needs the confirming press, which a flash never makes.
//
// Flash (wired NodeMCU only, on D3; on a soldered D1 mini D3 drives the display): a 0.5-2 s press scrolls the IP
// address, and pressed during the start-up window it opens the setup hotspot.
#include <ESP8266WiFi.h>
#include <Ticker.h>
#include <sys/time.h>
#include <user_interface.h>
#include "app.h"

// ---------------------------------------------------------------- RST
static const uint32_t RTC_MAGIC  = 0x484D5233;     // "HMR3"
// In 4-byte blocks of the RTC user memory (0-127). Blocks 0-31 belong to the boot loader: an update leaves its "copy
// the new firmware" instruction there for the restart, and up to 3.1.0 this note sat at block 16 and, rewritten every
// 0.2 s, overwrote that instruction: the board restarted on its old firmware. Blocks 32-57 are the sign-ins (portal.cpp).
static const uint32_t RTC_BLOCK  = 64;
static const time_t   TIME_VALID = 1700000000;     // earlier = NTP hasn't answered yet

struct RtcNote {
  uint32_t magic;
  uint32_t presses;      // RST presses in a row so far
  uint32_t inWindow;     // 1 while the start-up window that followed a RST press is open
  uint32_t sec, ms;      // the internet time a moment ago; 0 = not known in this run
  uint32_t firmware;     // which firmware wrote this note (part of its MD5)
  uint32_t askErase;     // 1 while the X flashes: a RST press now confirms the factory reset
  uint32_t check;
};
static RtcNote note;
static Ticker clockTick;
static uint64_t pressedAtMs = 0;                   // the internet time (ms) when RST went down
static int8_t holdVerdict = -2;
static bool eraseConfirmed = false;

static uint32_t checksum(const RtcNote& n) {
  return (n.magic ^ (n.presses * 2654435761u) ^ (n.inWindow * 40503u) ^ n.sec ^ (n.ms << 16) ^ n.firmware ^
          (n.askErase * 7919u)) + 0x5A5A1234u;
}

static uint32_t firmwareId() {
  return strtoul(ESP.getSketchMD5().substring(0, 8).c_str(), nullptr, 16);
}

static void noteWrite() {
  note.magic = RTC_MAGIC;
  note.check = checksum(note);
  ESP.rtcUserMemoryWrite(RTC_BLOCK, (uint32_t*)&note, sizeof(note));
}

static void clockNote() {                          // every 0.2 s, from a timer: it keeps going during slow checks
  timeval tv;
  gettimeofday(&tv, nullptr);
  if (tv.tv_sec < TIME_VALID) return;
  note.sec = tv.tv_sec;
  note.ms = tv.tv_usec / 1000;
  noteWrite();
}

uint8_t rstBegin() {
  RtcNote old;
  bool valid = ESP.rtcUserMemoryRead(RTC_BLOCK, (uint32_t*)&old, sizeof(old)) && old.magic == RTC_MAGIC &&
               old.check == checksum(old);
  bool byRst = ESP.getResetInfoPtr()->reason == REASON_EXT_SYS_RST;
  uint32_t fw = firmwareId();
  bool sameFirmware = valid && old.firmware == fw;
  uint8_t presses = 0;
  if (byRst) presses = (valid && old.inWindow) ? (uint8_t)min<uint32_t>(old.presses + 1, 9) : 1;
  eraseConfirmed = byRst && sameFirmware && old.askErase;
  if (byRst && sameFirmware && old.sec && !eraseConfirmed) {
    pressedAtMs = (uint64_t)old.sec * 1000 + old.ms;
    holdVerdict = -1;
  }
  if (valid && !sameFirmware) Serial.println(F("New firmware: this start isn't a RST hold"));
  note = RtcNote();
  note.firmware = fw;
  note.presses = presses;
  note.inWindow = byRst ? 1 : 0;
  note.sec = note.ms = 0;                          // this run's time isn't known yet: a press now can't be timed
  noteWrite();
  clockTick.attach_ms(200, clockNote);
  return presses;
}

void rstClockPause(bool on) {                      // an update is installing: leave the RTC memory alone
  if (on) clockTick.detach();
  else clockTick.attach_ms(200, clockNote);
}

void rstWindowOver() {
  note.inWindow = 0;
  noteWrite();
}

bool rstEraseConfirmed() { return eraseConfirmed; }

void rstAskErase(bool on) {
  note.askErase = on ? 1 : 0;
  noteWrite();
}

int8_t rstHoldVerdict() {
  if (holdVerdict != -1) return holdVerdict;
  timeval tv;
  gettimeofday(&tv, nullptr);
  if (tv.tv_sec < TIME_VALID) return -1;
  uint64_t nowMs = (uint64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
  int64_t held = (int64_t)(nowMs - millis()) - (int64_t)pressedAtMs;   // the chip started when RST was let go
  holdVerdict = (held >= 10000 && held <= 20000) ? 1 : 0;
  Serial.printf_P(PSTR("\nRST was held about %.1f s\n"), held / 1000.0);
  return holdVerdict;
}

// ---------------------------------------------------------------- the IP address on the display
void showIp() {
  String text = consoleInPortal ? WiFi.softAPIP().toString()
                                : WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String("0.0.0.0");
  Serial.printf_P(PSTR("\n[display] showing %s\n"), text.c_str());
  displayScroll(String(F("  ")) + text);
}

// ---------------------------------------------------------------- Flash (wired NodeMCU)
// An interrupt times each press, so a press during a slow check isn't missed.
static const uint8_t PIN_FLASH = D3;               // GPIO0, active LOW
static volatile uint32_t btnDownAt = 0, btnHeldMs = 0;
static volatile bool btnEvent = false;
static bool flashReady = false;

IRAM_ATTR static void btnIsr() {
  uint32_t now = micros();
  if (digitalRead(PIN_FLASH) == LOW) {
    btnDownAt = now ? now : 1;
  } else if (btnDownAt) {
    btnHeldMs = (now - btnDownAt) / 1000;
    btnDownAt = 0;
    btnEvent = true;
  }
}

bool flashDown() {
  if (cfg.wiring != WIRING_WIRED) return false;
  if (!flashReady) { pinMode(PIN_FLASH, INPUT_PULLUP); flashReady = true; }
  return digitalRead(PIN_FLASH) == LOW;
}

void buttonBegin() {
  if (cfg.wiring != WIRING_WIRED) return;
  flashDown();
  attachInterrupt(digitalPinToInterrupt(PIN_FLASH), btnIsr, CHANGE);
}

void buttonPoll() {
  tapPoll();
  if (!btnEvent) return;
  noInterrupts();
  uint32_t held = btnHeldMs;
  btnEvent = false;
  interrupts();
  if (held < 500 || held > 2000) return;                  // bounces and long presses do nothing
  showIp();
}
