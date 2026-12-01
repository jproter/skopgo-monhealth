// Shared declarations for the HealthMon modules.
#pragma once
#include <Arduino.h>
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

struct Device {
  bool     enabled = false;
  uint8_t  kind = CK_TEXT;
  uint16_t slowMs = 0;                  // CK_WEB: slower than this = alarm; 0 = no limit
  String   name;
  String   url;
};

struct Settings {
  String   wifiSsid, wifiPass;          // the router the NodeMCU joins
  String   apSsid, apPass;              // the setup hotspot (Flash button at power-up)
  Device   dev[MAX_DEVICES];
  uint8_t  brightness = 4;              // 0..15
  int16_t  rotation = 0;                // image rotation in degrees: 0, 90, 180 or -90 (clockwise is positive)
  uint16_t checkEverySec = 15;
  bool     autoUpdate = true;
  uint8_t  updateHour = 3;              // local hour of the daily update check
  String   tz;                          // POSIX TZ string
};

extern Settings cfg;
void settingsDefaults();
bool settingsLoad();
bool settingsSave();

struct TzOption { const char* label; const char* posix; };
extern const TzOption TZ_OPTIONS[];
extern const uint8_t TZ_COUNT;

// ---------------------------------------------------------------- display (display.cpp)
enum Status { ST_UNKNOWN, ST_OK, ST_ALARM, ST_DOWN };

void displayInit(uint8_t brightness);
void displaySetBrightness(uint8_t brightness);
void displaySetRotation(int16_t degrees);         // 0, 90, 180 or -90; redraws what is shown
int16_t rotationDegrees(long degrees);             // any angle -> the nearest of 0, 90, 180, -90
void displayShow(const uint8_t frame[8]);          // row 0 = top, bit 7 = left column
void displayScroll(const String& text);            // scroll digits and dots once, right to left
bool displayScrolling();                           // true (and draws the next frame) while a scroll runs

extern const uint8_t SMILEY[8], EXCLAMATION[8], BELL[8], BELL_RAYS[8], WIFI_ICON[8], ARROW_DOWN[8], CORNER[8];

// ---------------------------------------------------------------- monitoring (monitor.cpp)
Status checkDevice(const Device& d, String& detail);
const char* statusName(Status s);

// ---------------------------------------------------------------- updates (updater.cpp)
void   timeSetup();                    // NTP + time zone, for the scheduled update
void   updateLoop();                   // call often: runs the daily check at cfg.updateHour
String updateNow();                    // check GitHub; install and restart if newer. Returns what happened.
String updateLastResult();
String localTimeText();

// ---------------------------------------------------------------- settings page (portal.cpp)
void portalRun();                      // the setup hotspot; never returns
void webBegin(bool setupHotspot);      // serve the page (on the router network: login admin + hotspot password)
void webPoll();                        // call often

// ---------------------------------------------------------------- Flash button after start-up (HealthMon.ino)
void buttonBegin();
void buttonPoll();                     // a 0.5-2 s press scrolls the board's IP address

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
