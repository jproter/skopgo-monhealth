// Shared declarations for the HealthMon modules.
#pragma once
#include <Arduino.h>
#include <functional>
#include "version.h"

#define UPDATE_REPO   "jproter/skopgo-monhealth"   // GitHub repository whose releases carry HealthMon.bin
#define UPDATE_ASSET  "HealthMon.bin"

// ---------------------------------------------------------------- settings (settings.cpp)
const uint8_t MAX_DEVICES = 10;

// How a device's answer is judged (monitor.cpp).
enum CheckKind : uint8_t {
  CK_TEXT = 0,   // JOTA2 style: 200 "OK" = ok, "ALARM" or 503 = alarm, 404 = alarm (not deployed), no answer = down
  CK_WEB  = 1,   // web page: HTTP < 400 = ok (alarm when slower than slowMs), HTTP >= 400 or no answer = down
  CK_JSON = 2,   // JSON {"status": ...}: "ok" = ok, "degraded" or 404 = alarm, anything else or no answer = down
};
const uint8_t CK_COUNT = 3;
const char* checkKindName(uint8_t k);

// How the MAX7219 module is connected (display.cpp). Changing it needs a restart.
enum Wiring : uint8_t {
  WIRING_SOLDERED = 0,   // D1 mini soldered straight onto the module's input pins: DIN D4, CS D3, CLK D2
  WIRING_WIRED    = 1,   // wires, e.g. a NodeMCU on a breadboard: DIN D7, CS D6, CLK D5, and the Flash button on D3
};
const char* wiringName(uint8_t w);

// How the display shows each overall result (HealthMon.ino), set on the settings page.
const uint8_t BLINK_TYPES = 3;
struct BlinkType { uint16_t onMs, offMs; };      // 100-10000 ms each
enum IndKind : uint8_t { IND_OK, IND_ALARM, IND_DOWN, IND_START, IND_COUNT };   // IND_START: from power-up to the first checks
struct Indication {
  bool    blink = false;
  uint8_t type = 0;                     // which blink type, 0-2 (shown as 1-3)
  uint8_t on[8] = {0}, off[8] = {0};    // row 0 = top, bit 7 = left; off is used only when it blinks
};
void indicationDefault(uint8_t kind, Indication& out);
String frameHex(const uint8_t f[8]);    // 16 hex digits, row 0 first
bool   frameFromHex(const String& hex, uint8_t f[8]);

struct Device {
  bool     enabled = false;
  uint8_t  kind = CK_TEXT;
  uint16_t slowMs = 0;                  // CK_WEB: slower than this = alarm; 0 = no limit
  String   name;
  String   url;
};

struct Settings {
  String   wifiSsid, wifiPass;          // the router the board joins
  String   apSsid, apPass;              // the setup hotspot
  Device   dev[MAX_DEVICES];
  uint8_t  brightness = 4;              // 0..15
  int16_t  rotation = 0;                // image rotation in degrees: 0, 90, 180 or -90 (clockwise is positive)
  uint16_t checkEverySec = 15;
  uint8_t  retries = 2;                 // a device newly worse than before is checked this many times more (0-5) first
  bool     autoUpdate = true;
  uint8_t  updateHour = 3;              // local hour of the daily update check
  String   tz;                          // POSIX TZ string
  uint8_t  wiring = WIRING_SOLDERED;
  String   webSalt, webHash;            // the settings page's password; no hash = none yet (the first sign-in sets one)
  BlinkType blinks[BLINK_TYPES] = {{2000, 500}, {500, 500}, {200, 800}};
  Indication ind[IND_COUNT];            // all good, alarm, error (down), start-up: set by settingsDefaults
  uint8_t  checkLed = 1;                // the top-right LED while a check runs: 0 = off, 1 = lit, 2-4 = blink type 1-3
  bool     tapOn = true;                // a tap sensor is fitted (taps.cpp)
  uint16_t tapMin = 1;                  // a knock counts as a tap from this many changes on DO (its strength), 1-500
  uint16_t quietMin = 60;               // 3 taps silence the devices failing now for this many minutes (1-1440)
  bool     quietWorse = true;           // a silenced device that gets worse (alarm -> down) shows again
  bool     quietRecover = true;         // a silenced device that recovers, then fails again, shows again
  bool     quietKeep = true;            // the silence survives a restart (needs the internet time)
};

extern Settings cfg;
void settingsDefaults();
bool settingsLoad();
bool settingsSave();
void setWebPassword(const String& pass);   // empty = none
bool webPasswordOk(const String& pass);    // with no password yet, only an empty one matches
void factoryReset();                       // erase every setting, blink the display, restart. Never returns.
String boardTag();                         // the chip ID as 6 hex digits, as in the hotspot's name

struct TzOption { const char* label; const char* posix; };
extern const TzOption TZ_OPTIONS[];
extern const uint8_t TZ_COUNT;

// ---------------------------------------------------------------- display (display.cpp)
enum Status { ST_UNKNOWN, ST_OK, ST_ALARM, ST_DOWN };

void displayInit(uint8_t brightness, uint8_t wiring);
void displaySetBrightness(uint8_t brightness);
void displaySetRotation(int16_t degrees);         // 0, 90, 180 or -90; redraws what is shown
int16_t rotationDegrees(long degrees);             // any angle -> the nearest of 0, 90, 180, -90
void displayShow(const uint8_t frame[8]);          // row 0 = top, bit 7 = left column; steady, no check LED
void displayBlink(const uint8_t on[8], const uint8_t off[8], uint16_t onMs, uint16_t offMs);   // alternate (0 ms = steady)
void displayCheckLed(uint8_t mode, uint16_t onMs, uint16_t offMs);   // top-right LED over it: 0 = no, 1 = lit, 2 = blinking
void displayGlyph(char c);                         // one digit in the middle, with the top-right LED lit
void displayAll(bool on);                          // every LED on or off
void displayTest();                                // light the matrix in four steps (about 8 s), then restore it
void displayFreeze(bool on);                       // stop (or resume) sending anything to the module (diagnostic)
void displayScroll(const String& text);            // scroll text once, right to left (accents dropped)
bool displayScrolling();                           // true (and draws the next frame) while a scroll runs

extern const uint8_t SMILEY[8], EXCLAMATION[8], BELL[8], BELL_RAYS[8], WIFI_ICON[8], WIFI_CROSSED[8], ARROW_DOWN[8], CORNER[8];

// ---------------------------------------------------------------- monitoring (monitor.cpp, HealthMon.ino)
Status checkDevice(const Device& d, String& detail);
const char* statusName(Status s);
void runCheck();                       // ask every monitored device now and show the result
void requestCheck();                   // run a check at the next turn of the main loop
void refreshOverall();                 // work out overallStatus again from the last results and the silence
void previewIndication(const Indication& ind, const BlinkType& bt);   // show it on the display for 8 s

// HTTPS connections (quiettls.h, monitor.cpp): interrupts kept quiet while BearSSL sets one up.
void     tlsQuiet(bool on);            // nests: the display timer and the tap sensor pause until every "on" is undone
void     tlsStackInit();               // first thing at start-up: BearSSL's stack, enlarged and kept (monitor.cpp)
uint32_t tlsStackSize();
void     tlsNoteStack(uint32_t used);  // BearSSL stack used by a connection (0 = measure it)
void     tlsNoteError(int bearsslError);   // the error a connection ended with (0 = none: ignored)
uint32_t tlsStackPeak();               // the most since start-up, of tlsStackSize()
void     displayQuiet(bool on);        // stop (or restart) the display timer; the module keeps its image
void     tapQuiet(bool on);            // stop (or restart) listening to the tap sensor

// ---------------------------------------------------------------- updates (updater.cpp)
void   timeSetup();                    // NTP + time zone, for the scheduled update
void   updateLoop();                   // call often: runs the daily check at cfg.updateHour
String updateNow();                    // check GitHub; install and restart if newer. Returns what happened.
String updateLastResult();
uint16_t updateResultSeq();            // goes up with every new result
struct Release { String tag; String date; bool bin = false; bool pre = false; };   // date: YYYY-MM-DD
uint8_t updateReleases(Release out[], uint8_t max, String& err);   // GitHub's releases, newest version first
String updateTo(const String& tag);    // install release tag (newer or older); restarts on success, else the error
int    compareVersions(String a, String b);   // "v2.1.0" vs "2.0.1": -1, 0 or 1
String localTimeText();

// ---------------------------------------------------------------- settings page (portal.cpp)
enum PortalReason : uint8_t {
  PORTAL_ASKED,                        // RST twice, Flash at start-up, or the serial menu
  PORTAL_NO_WIFI,                      // no network saved, or it can't be joined: back to monitoring once it can
};
void portalRun(PortalReason why);      // the setup hotspot; never returns
void webBegin(bool setupHotspot);      // serve the page (it always asks for the page's password)
void webPoll();                        // call often
void webSessionsClear();               // sign everyone out (factory reset)
String jsonString(const String& s);    // s as a quoted, escaped JSON string

// ---------------------------------------------------------------- history.cpp: failure log and uptime
void historyBegin();                   // at start-up: failures still open before the restart become "reset"
void historyNoteCheck(uint8_t i, Status before, Status now, uint32_t startedMs);   // after each confirmed check
void historyIdle(uint8_t i);           // device i isn't checked (switched off or removed)
void historyPoll();                    // call often: starts once the time is known, saves the uptime every 10 min
void historyFlush();                   // before a planned restart: saves the hour under way
// Why the firmware restarts the board; the log says so after the restart. All but WHY_HOTSPOT keep the failures under
// way open (the hotspot means monitoring stopped for a while: those become "reset").
enum RestartWhy : uint8_t { WHY_UNKNOWN, WHY_PAGE, WHY_MENU, WHY_SETTING, WHY_UPDATE, WHY_UPLOAD, WHY_RADIO, WHY_HOTSPOT };
[[noreturn]] void restartPlanned(RestartWhy why);
// The log on the Status page: besides device failures, these. Kept for 7 days.
enum LogKind : uint8_t { LOG_RESTART = 10, LOG_UPDATE = 11, LOG_ERROR = 12, LOG_INFO = 13 };
void logEvent(LogKind kind, const String& text);   // dated now, or once the internet time is known
void historyClear();                   // factory reset
void historyJson(const std::function<void(const String&)>& out);   // the log and the uptime, for the settings page

// ---------------------------------------------------------------- buttons (button.cpp)
uint8_t rstBegin();                    // first thing at start-up: RST presses in a row that led here (0 = none)
void    rstClockPause(bool on);        // stops (and restarts) the RST note's 0.2 s timer, while an update installs
void    rstWindowOver();               // the start-up window is over: the next RST press starts a new count
int8_t  rstHoldVerdict();              // 1 = RST was held 10-20 s, 0 = not, -1 = no internet time yet, -2 = can't tell
void    rstAskErase(bool on);          // while on, a RST press confirms the factory reset (checked at the next start)
bool    rstEraseConfirmed();           // this start is that confirming press
bool    flashDown();                   // the Flash button is held now (wired NodeMCU only)
void    buttonBegin();                 // from now on, short Flash presses show the IP address (wired NodeMCU only)
void    buttonPoll();                  // call often (also runs the tap sensor and the silence clock)
void    showIp();                      // scroll the board's address once

// ---------------------------------------------------------------- taps and silence (taps.cpp)
void    tapApply();                    // after settingsLoad, and when cfg.tapOn changes: power the sensor and listen
void    tapPoll();                     // call often: acts on a finished run of taps, ends the silence when it's over
String  tapPinsText();                 // where the sensor goes for the wiring in use
uint8_t tapLastCount();                // the last run of taps (0 = none since start-up)
enum TapVerdict : uint8_t { TAP_COUNTED, TAP_WEAK, TAP_SOON };
struct TapBurst { uint16_t edges; uint16_t ms; uint8_t verdict; uint32_t at; uint32_t seq; };   // one knock: changes on DO, length, millis() at its end, its number
uint8_t tapRecent(TapBurst out[], uint8_t max);   // the last knocks, newest first (up to 8)
extern bool tapLog;                    // print every knock on the serial port
void    tapCalibrate(bool on);         // while on (at most 2 min), knocks are only measured: taps do nothing
bool    tapCalibrating();
uint32_t tapLastAgoSec();
String  errorsText();                  // "2 errs   1- Name   2- Name   end"
void    showErrors();                  // scroll that once
uint8_t silenceStart();                // silence the devices failing now; returns how many (0 = none, nothing changes)
void    silenceEnd();                  // every silenced device shows again
void    silenceLoad();                 // at start-up: a silence kept from before the restart (cfg.quietKeep)
void    silenceSaveSetting();          // cfg.quietKeep changed: write or remove the kept silence
void    silenceAfterCheck(uint8_t i, Status s);   // apply the rules to device i's new result
bool    silenceHides(uint8_t i, Status s);        // device i failing with s is silenced (shown as fine)
bool    silenceActive();
uint8_t silenceHidingCount();          // devices failing right now but silenced
String  silenceUntilText();            // "15:30", or "" when no silence or the time isn't known
uint32_t silenceLeftSec();             // 0 = no silence

// ---------------------------------------------------------------- serial console (console.cpp)
void consoleBegin();
void consolePoll();                    // call often, in every loop that waits
extern bool consoleInPortal;           // set by portalRun
extern bool consoleLog;                // print every check as it happens
extern bool consoleWantsPortal;        // the menu asked to open the setup hotspot

// ---------------------------------------------------------------- last results (HealthMon.ino)
extern Status overallStatus;
extern uint32_t lastCheckAt;           // millis() of the last finished check; 0 = none yet
extern Status lastStatus[MAX_DEVICES];
extern String lastDetail[MAX_DEVICES];
