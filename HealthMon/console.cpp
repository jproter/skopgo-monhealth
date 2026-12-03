// Serial console (115200 baud): a numbered menu, always listening — while monitoring, in the setup hotspot and
// during start-up. Every setting of the setup page is here. Changes are saved at once. Enter redraws the menu.
//
// It never blocks the main loop: each line typed is handled by the menu state it was typed in.
#include <ESP8266WiFi.h>
#include "app.h"

bool consoleLog = false;               // print every check as it happens
bool consoleWantsPortal = false;       // the main loop opens the setup hotspot

enum Menu : uint8_t {
  M_MAIN,
  M_WIFI, M_WIFI_PICK, A_SSID, A_PASS,
  M_AP, A_AP_NAME, A_AP_PASS,
  M_DEVS, M_DEV, A_DEV_URL, A_DEV_NAME, A_DEV_KIND, A_DEV_SLOW,
  M_DISPLAY, A_BRIGHT, A_EVERY, A_RETRIES, A_ROT, A_WIRING,
  M_UPD, A_HOUR, A_TZ,
  A_FACTORY, A_WEBPASS,
  M_TAPS, A_QUIET_MIN, A_TAP_MIN,
  M_VERSIONS, A_VER_YES,
  A_BLINK, A_CHECKLED,
};

static Menu menu = M_MAIN;
static String line;
static bool lastWasCR = false;
static int8_t devIdx = -1;             // device being edited (0-based)
static bool adding = false;            // A_DEV_URL / A_DEV_NAME for a new device
static bool passIsNew = false;         // A_PASS right after choosing a network: Enter = open network
static const uint8_t MAX_SCAN = 15;
static String scanned[MAX_SCAN];
static uint8_t scanCount = 0;

static const uint8_t MAX_VERS = 12;
static Release vers[MAX_VERS];
static uint8_t verCount = 0;
static int8_t verPick = -1;

static const char* RULE = "----------------------------------------------";

static const char* onOff(bool b) { return b ? "on" : "off"; }
static const char* secret(const String& s) { return s.length() ? "set" : "none"; }

static String tzLabel() {
  for (uint8_t i = 0; i < TZ_COUNT; i++)
    if (cfg.tz == TZ_OPTIONS[i].posix) return TZ_OPTIONS[i].label;
  return cfg.tz;
}

static String wifiLine() {
  if (WiFi.status() == WL_CONNECTED) return "connected to " + WiFi.SSID() + " (" + WiFi.localIP().toString() + ")";
  if (cfg.wifiSsid.isEmpty()) return "no network saved";
  return "not connected to " + cfg.wifiSsid;
}

static void save() {
  if (!settingsSave()) Serial.println(F("  Could not write the settings file."));
  else Serial.println(F("  Saved."));
}

static void rejoin() {
  if (cfg.wifiSsid.isEmpty()) return;
  WiFi.disconnect();
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  Serial.printf_P(PSTR("  Joining %s...\n"), cfg.wifiSsid.c_str());
}

static bool parseInt(String v, long lo, long hi, long& out) {
  v.trim();
  if (v.isEmpty() || v.length() > 6) return false;
  for (char c : v) if (!isDigit(c)) return false;
  out = v.toInt();
  return out >= lo && out <= hi;
}

static String secs(uint16_t ms) { return String(ms / 1000.0, 1); }

static String blinkText(uint8_t i) { return secs(cfg.blinks[i].onMs) + " s on / " + secs(cfg.blinks[i].offMs) + " s off"; }

static String checkLedText() {
  if (cfg.checkLed == 0) return "off";
  if (cfg.checkLed == 1) return "lit";
  return "blink type " + String(cfg.checkLed - 1);
}

static void item(int n, const String& text) { Serial.printf_P(PSTR(" %2d  %s\n"), n, text.c_str()); }

static void listDevices() {
  bool any = false;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (d.url.isEmpty()) continue;
    any = true;
    Serial.printf_P(PSTR(" %2u  %-16s %-4s %-6s %-5s %s\n"), i + 1, d.name.c_str(), d.enabled ? "on" : "off",
                  d.enabled ? statusName(lastStatus[i]) : "", d.kind == CK_WEB ? "web" : d.kind == CK_JSON ? "json" : "text",
                  d.url.c_str());
  }
  if (!any) Serial.println(F("     (no devices yet)"));
}

static void checkAll() {
  Serial.println(F("  Checking..."));
  bool any = false;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (d.url.isEmpty()) continue;
    any = true;
    String detail;
    Status s = checkDevice(d, detail);
    Serial.printf_P(PSTR("  %2u %-16s %-6s %s%s\n"), i + 1, d.name.c_str(), statusName(s), detail.c_str(), d.enabled ? "" : "  (not monitored)");
  }
  if (!any) Serial.println(F("  No devices saved."));
}

static String silenceLine() {
  if (!silenceActive()) return "off";
  String until = silenceUntilText();
  return String(silenceHidingCount()) + " hidden, " + (until.length() ? String(F("until ")) + until : String((silenceLeftSec() + 59) / 60) + " min left");
}

static String lastTapLine() {
  if (!cfg.tapOn) return "sensor off";
  if (!tapLastCount()) return "none since start-up";
  return String(tapLastCount()) + (tapLastCount() == 1 ? " tap, " : " taps, ") + tapLastAgoSec() + " s ago";
}

static void printStatus() {
  Serial.printf_P(PSTR("  Firmware   %s\n"), FW_VERSION);
  Serial.printf_P(PSTR("  Mode       %s\n"), consoleInPortal ? "setup hotspot open" : "monitoring");
  uint32_t up = millis() / 60000;
  Serial.printf_P(PSTR("  Running    %lu h %lu min (last restart: %s)\n"), (unsigned long)(up / 60), (unsigned long)(up % 60), ESP.getResetReason().c_str());
  Serial.printf_P(PSTR("  HTTPS      BearSSL stack peak %lu of %lu bytes, free memory %u bytes (biggest block %u)\n"),
                  (unsigned long)tlsStackPeak(), (unsigned long)tlsStackSize(), ESP.getFreeHeap(), ESP.getMaxFreeBlockSize());
  Serial.printf_P(PSTR("  Wiring     %s\n"), wiringName(cfg.wiring));
  Serial.printf_P(PSTR("  Page       password %s\n"), cfg.webHash.length() ? "set" : "not set yet (the next sign-in sets one)");
  Serial.printf_P(PSTR("  Wi-Fi      %s\n"), wifiLine().c_str());
  if (WiFi.status() == WL_CONNECTED) Serial.printf_P(PSTR("  Signal     %d dBm\n"), WiFi.RSSI());
  Serial.printf_P(PSTR("  Time       %s\n"), localTimeText().c_str());
  Serial.printf_P(PSTR("  Overall    %s\n"), statusName(overallStatus));
  Serial.printf_P(PSTR("  Silence    %s\n"), silenceLine().c_str());
  Serial.printf_P(PSTR("  Last tap   %s\n"), lastTapLine().c_str());
  Serial.printf_P(PSTR("  Update     %s\n"), updateLastResult().c_str());
  Serial.println(F("  Devices:"));
  listDevices();
}

// ---------------------------------------------------------------- drawing each menu
static void draw() {
  Serial.println();
  switch (menu) {
    case M_MAIN:
      Serial.println(RULE);
      Serial.printf_P(PSTR(" SkopGO HealthMon %s - %s - %s\n"), FW_VERSION, consoleInPortal ? "setup hotspot open" : "monitoring",
                    overallStatus == ST_UNKNOWN ? "no result yet" : statusName(overallStatus));
      Serial.printf_P(PSTR(" Wi-Fi: %s\n"), wifiLine().c_str());
      Serial.println(RULE);
      item(1, F("Status"));
      item(2, F("Wi-Fi (router)"));
      item(3, F("Setup hotspot"));
      item(4, F("Monitored devices"));
      item(5, F("Display"));
      item(6, F("Updates"));
      item(7, F("Check devices now"));
      item(8, String("Live check log: ") + onOff(consoleLog));
      item(9, consoleInPortal ? "Setup hotspot is open" : "Open the setup hotspot now");
      item(10, F("Restart"));
      item(11, F("Factory reset"));
      item(12, String("Settings page password: ") + (cfg.webHash.length() ? "set (remove it)" : "not set yet"));
      item(13, F("Display test"));
      item(14, F("Taps and silence"));
      Serial.print(F("Choose: "));
      break;

    case M_TAPS:
      Serial.println(F(" Taps and silence"));
      Serial.printf_P(PSTR("   Sensor     %s\n   Last tap   %s\n   Silence    %s\n"), tapPinsText().c_str(), lastTapLine().c_str(),
                    silenceLine().c_str());
      Serial.println(F("   1 tap = error list, 2 taps = IP address, 3 taps = silence the current errors"));
      item(1, String("Tap sensor: ") + onOff(cfg.tapOn) + " (switch)");
      item(2, String(F("Silence for: ")) + String(cfg.quietMin) + " min");
      item(3, String("A silenced device that gets worse (alarm to down) shows again: ") + onOff(cfg.quietWorse) + " (switch)");
      item(4, String("A silenced device that recovers, then fails again, shows again: ") + onOff(cfg.quietRecover) + " (switch)");
      item(5, String("Keep the silence after a restart: ") + onOff(cfg.quietKeep) + " (switch)");
      item(6, silenceActive() ? "End the silence now" : "Silence the current errors now");
      item(7, F("Show the error list on the display"));
      item(8, String(F("Minimum strength: ")) + String(cfg.tapMin) + " change" + (cfg.tapMin == 1 ? "" : "s") + " (1 = every knock counts)");
      item(9, String("Live knock log: ") + onOff(tapLog) + " (switch; prints each knock's strength)");
      item(0, F("Back"));
      Serial.print(F("Choose: "));
      break;

    case A_QUIET_MIN:
      Serial.print(F("Minutes of silence, 1 to 1440: "));
      break;

    case A_TAP_MIN:
      Serial.print(F("Minimum strength, 1 to 500 changes (switch on the live knock log to see each knock's): "));
      break;

    case M_WIFI:
      Serial.println(F(" Wi-Fi (router)"));
      Serial.printf_P(PSTR("   Network   %s\n   Password  %s\n   Now       %s\n"), cfg.wifiSsid.length() ? cfg.wifiSsid.c_str() : "(none)",
                    secret(cfg.wifiPass), wifiLine().c_str());
      item(1, F("Pick a network from a scan"));
      item(2, F("Type the network name"));
      item(3, F("Change the password"));
      item(0, F("Back"));
      Serial.print(F("Choose: "));
      break;

    case M_WIFI_PICK:
      Serial.println(F(" Scanning..."));
      {
        int n = WiFi.scanNetworks();
        scanCount = 0;
        for (int i = 0; i < n && scanCount < MAX_SCAN; i++) {
          String s = WiFi.SSID(i);
          bool dup = s.isEmpty();
          for (uint8_t j = 0; j < scanCount && !dup; j++) dup = scanned[j] == s;
          if (dup) continue;
          scanned[scanCount++] = s;
          Serial.printf_P(PSTR(" %2u  %-24s %4d dBm%s\n"), scanCount, s.c_str(), WiFi.RSSI(i), WiFi.encryptionType(i) == ENC_TYPE_NONE ? "  open" : "");
        }
        WiFi.scanDelete();
      }
      if (!scanCount) Serial.println(F("     (none found)"));
      item(0, F("Back"));
      Serial.print(F("Choose a network: "));
      break;

    case A_SSID:
      Serial.print(F("Network name (Enter = back): "));
      break;

    case A_PASS:
      if (passIsNew) Serial.printf_P(PSTR("Password for %s (Enter = open network): "), cfg.wifiSsid.c_str());
      else Serial.print(F("New password (Enter = keep it): "));
      break;

    case M_AP:
      Serial.println(F(" Setup hotspot (used the next time setup opens)"));
      Serial.printf_P(PSTR("   Name      %s\n   Password  %s\n"), cfg.apSsid.c_str(), secret(cfg.apPass));
      item(1, F("Change the name"));
      item(2, F("Change the password"));
      item(0, F("Back"));
      Serial.print(F("Choose: "));
      break;

    case A_AP_NAME:
      Serial.printf_P(PSTR("Hotspot name (Enter = keep \"%s\"): "), cfg.apSsid.c_str());
      break;

    case A_AP_PASS:
      Serial.print(F("Hotspot password, 8 or more characters (Enter = keep it): "));
      break;

    case M_DEVS:
      Serial.println(F(" Monitored devices       on   last   check URL"));
      listDevices();
      Serial.println(F("  a  Add a device"));
      item(0, F("Back"));
      Serial.print(F("Choose a device to edit, or a: "));
      break;

    case M_DEV: {
      const Device& d = cfg.dev[devIdx];
      Serial.printf_P(PSTR(" Device %d: %s\n   URL        %s\n   Monitored  %s\n   Last       %s %s\n"), devIdx + 1, d.name.c_str(), d.url.c_str(),
                    onOff(d.enabled), statusName(lastStatus[devIdx]), lastDetail[devIdx].c_str());
      item(1, F("Rename"));
      item(2, F("Change the URL"));
      item(3, String("Check type: ") + checkKindName(d.kind));
      item(4, String(F("Slow limit: ")) + (d.kind != CK_WEB ? String("only for web pages") : d.slowMs ? String(d.slowMs) + " ms" : String("none")));
      item(5, String("Monitored: ") + onOff(d.enabled) + " (switch)");
      item(6, F("Check it now"));
      item(7, F("Remove"));
      item(0, F("Back"));
      Serial.print(F("Choose: "));
      break;
    }

    case A_DEV_URL:
      if (adding) Serial.print(F("URL, http://... or https://... (Enter = cancel): "));
      else Serial.printf_P(PSTR("New URL (Enter = keep %s): "), cfg.dev[devIdx].url.c_str());
      break;

    case A_DEV_NAME:
      if (adding) Serial.printf_P(PSTR("Name (Enter = \"Device %d\"): "), devIdx + 1);
      else Serial.printf_P(PSTR("New name (Enter = keep \"%s\"): "), cfg.dev[devIdx].name.c_str());
      break;

    case A_DEV_KIND:
      Serial.println(F(" How is its answer judged?"));
      item(1, F("OK/ALARM text   200 OK = fine, ALARM or 503 = alarm (JOTA2)"));
      item(2, F("Web page        HTTP below 400 = fine, 400 and up = down"));
      item(3, F("JSON status     {\"status\":\"ok\"} = fine, \"degraded\" = alarm"));
      Serial.print(adding ? F("Choose (Enter = web page): ") : F("Choose (Enter = keep it): "));
      break;

    case A_DEV_SLOW:
      Serial.print(F("Slower than how many ms is an alarm? (0 = no limit, Enter = 3000): "));
      break;

    case M_DISPLAY:
      Serial.println(F(" Display"));
      item(1, String(F("Brightness: ")) + String(cfg.brightness) + " (0 to 15)");
      item(2, String(F("Check every: ")) + String(cfg.checkEverySec) + " s");
      item(3, String(F("Image rotation: ")) + String(cfg.rotation) + " degrees");
      item(4, String("Wiring: ") + wiringName(cfg.wiring));
      item(5, F("Display test"));
      item(6, F("Glitch hunt: normal, sending stopped, radio off (about 1 min, then restarts)"));
      item(7, String(F("Blink types: 1 = ")) + blinkText(0) + ", 2 = " + blinkText(1) + ", 3 = " + blinkText(2));
      item(8, String(F("Top-right LED while checking: ")) + checkLedText());
      item(9, F("Status images: back to the defaults (they're drawn on the settings page, Display)"));
      item(10, String(F("Retries before an error: ")) + String(cfg.retries) + F(" (a new alarm or offline is checked again first)"));
      item(0, F("Back"));
      Serial.print(F("Choose: "));
      break;

    case A_ROT:
      Serial.println(F(" Image rotation (from the image as built)"));
      item(1, F("0 degrees"));
      item(2, F("90 degrees clockwise"));
      item(3, F("180 degrees"));
      item(4, F("-90 degrees (counter-clockwise)"));
      Serial.print(F("Choose (Enter = keep it): "));
      break;

    case A_WIRING:
      Serial.println(F(" How is the display module connected? (the board restarts)"));
      item(1, wiringName(WIRING_SOLDERED));
      item(2, wiringName(WIRING_WIRED));
      Serial.print(F("Choose (Enter = keep it): "));
      break;

    case A_BRIGHT:
      Serial.print(F("Brightness 0 to 15: "));
      break;

    case A_BLINK:
      Serial.print(F("Blink type, seconds on, seconds off, e.g. 1 2.0 0.5 (0.1 to 10 s; Enter = back): "));
      break;

    case A_CHECKLED:
      Serial.println(F(" The top-right LED while a check runs"));
      item(1, F("Off"));
      item(2, F("Lit"));
      item(3, String(F("Blink type 1 (")) + blinkText(0) + ")");
      item(4, String(F("Blink type 2 (")) + blinkText(1) + ")");
      item(5, String(F("Blink type 3 (")) + blinkText(2) + ")");
      Serial.print(F("Choose (Enter = keep it): "));
      break;

    case A_EVERY:
      Serial.print(F("Seconds between checks, 5 to 3600: "));
      break;

    case A_RETRIES:
      Serial.print(F("Retries before a device shows an alarm or offline, 0 to 5 (3 s apart): "));
      break;

    case M_UPD: {
      char hour[8];
      snprintf(hour, sizeof(hour), "%02u:00", cfg.updateHour);
      Serial.println(F(" Updates"));
      Serial.printf_P(PSTR("   Firmware   %s\n   Time now   %s\n   Last       %s\n"), FW_VERSION, localTimeText().c_str(), updateLastResult().c_str());
      item(1, String("Automatic daily update: ") + onOff(cfg.autoUpdate) + " (switch)");
      item(2, String("Update hour: ") + hour);
      item(3, String(F("Time zone: ")) + tzLabel());
      item(4, F("Update now"));
      item(5, F("Check versions: install a newer one, or go back to an older one"));
      item(0, F("Back"));
      Serial.print(F("Choose: "));
      break;
    }

    case A_HOUR:
      Serial.print(F("Hour of the daily update, 0 to 23: "));
      break;

    case M_VERSIONS: {
      Serial.println(F(" Checking GitHub..."));
      String err;
      verCount = updateReleases(vers, MAX_VERS, err);
      if (!verCount) {
        Serial.printf_P(PSTR("  Could not list the releases: %s\n"), err.c_str());
        menu = M_UPD;
        draw();
        return;
      }
      uint8_t newer = 0;
      for (uint8_t i = 0; i < verCount; i++) if (compareVersions(vers[i].tag, FW_VERSION) > 0) newer++;
      Serial.printf_P(PSTR(" Installed %s. %s\n"), FW_VERSION, newer ? (String(newer) + (newer == 1 ? " newer version." : " newer versions.")).c_str()
                                                              : "It's the latest.");
      for (uint8_t i = 0; i < verCount; i++) {
        int c = compareVersions(vers[i].tag, FW_VERSION);
        Serial.printf_P(PSTR(" %2u  %-8s %-10s %s%s\n"), i + 1, vers[i].tag.c_str(), vers[i].date.c_str(),
                      c > 0 ? "newer" : c < 0 ? "older (go back)" : "installed", vers[i].bin ? "" : ", no HealthMon.bin");
      }
      item(0, F("Back"));
      Serial.print(F("Choose a version to install: "));
      break;
    }

    case A_VER_YES:
      Serial.printf_P(PSTR("Go back from %s to the older %s? Settings are kept; ones added since are ignored by it.%s Type YES: "),
                    FW_VERSION, vers[verPick].tag.c_str(),
                    compareVersions(vers[verPick].tag, "2.0.0") < 0 ? " Before 2.0.0 only the wired pins are driven (a soldered D1 mini stays dark)." : "");
      break;

    case A_TZ:
      for (uint8_t i = 0; i < TZ_COUNT; i++) item(i + 1, TZ_OPTIONS[i].label);
      item(0, F("Back"));
      Serial.print(F("Choose a time zone: "));
      break;

    case A_FACTORY:
      Serial.print(F("Erase every setting and restart? Type YES to confirm: "));
      break;

    case A_WEBPASS:
      Serial.print(F("Remove the settings page's password? The next sign-in sets a new one. Type YES to confirm: "));
      break;
  }
}

// Three 15 s phases, each announced by that many full blinks, to tell where display glitches come from: 1 normal,
// 2 nothing sent to the module (so only the module itself can change what it shows), 3 radio off. Then a restart,
// which turns the radio back on.
static void blinks(uint8_t n) {
  displayAll(false);
  delay(800);
  for (uint8_t i = 0; i < n; i++) { displayAll(true); delay(250); displayAll(false); delay(350); }
  delay(500);
}

static void hold(const uint8_t* frame, uint32_t ms) {
  displayShow(frame);
  uint32_t t0 = millis();
  while (millis() - t0 < ms) { webPoll(); delay(10); }
}

static void glitchHunt() {
  const uint8_t* img = consoleInPortal ? WIFI_ICON : SMILEY;
  Serial.println(F("  Phase 1 (1 blink): normal, 15 s"));
  blinks(1);
  hold(img, 15000);
  Serial.println(F("  Phase 2 (2 blinks): nothing sent to the module, 15 s"));
  blinks(2);
  displayShow(img);
  delay(20);                                    // let the image go out once
  displayFreeze(true);
  hold(img, 15000);
  displayFreeze(false);
  Serial.println(F("  Phase 3 (3 blinks): radio off, 15 s"));
  blinks(3);
  WiFi.mode(WIFI_OFF);
  WiFi.forceSleepBegin();
  displayShow(img);
  uint32_t t0 = millis();
  while (millis() - t0 < 15000) delay(10);
  Serial.println(F("  Done. Restarting to turn the radio back on..."));
  delay(100);
  ESP.restart();
}

static void go(Menu m) { menu = m; draw(); }
static void bad() { Serial.println(F("  Not an option.")); draw(); }

static void go(Menu m);

// The last step of adding or editing a device's check type.
static void finishDevice() {
  if (adding) {
    cfg.dev[devIdx].enabled = true;
    adding = false;
    save();
    Serial.printf_P(PSTR("  Added %s (%s), monitored.\n"), cfg.dev[devIdx].name.c_str(), checkKindName(cfg.dev[devIdx].kind));
    go(M_DEVS);
    return;
  }
  save();
  go(M_DEV);
}

// ---------------------------------------------------------------- handling a typed line
static void handle(String in) {
  String t = in;
  t.trim();
  long n = -1;
  bool num = parseInt(t, 0, 99, n);

  switch (menu) {
    case M_MAIN:
      if (t.isEmpty()) { draw(); return; }
      if (!num) { bad(); return; }
      switch (n) {
        case 1: printStatus(); draw(); return;
        case 2: go(M_WIFI); return;
        case 3: go(M_AP); return;
        case 4: go(M_DEVS); return;
        case 5: go(M_DISPLAY); return;
        case 6: go(M_UPD); return;
        case 7: checkAll(); draw(); return;
        case 8: consoleLog = !consoleLog; Serial.printf_P(PSTR("  Live check log %s.\n"), onOff(consoleLog)); draw(); return;
        case 9:
          if (consoleInPortal) { Serial.println(F("  It's already open: join it and go to http://192.168.4.1")); draw(); }
          else { Serial.println(F("  Opening the setup hotspot...")); consoleWantsPortal = true; }
          return;
        case 10: Serial.println(F("  Restarting...")); historyFlush(); delay(100); ESP.restart(); return;
        case 11: go(A_FACTORY); return;
        case 12:
          if (cfg.webHash.isEmpty()) { Serial.println(F("  There's no password: the next sign-in sets one.")); draw(); return; }
          go(A_WEBPASS);
          return;
        case 13: displayTest(); draw(); return;
        case 14: go(M_TAPS); return;
      }
      bad(); return;

    case M_WIFI:
      if (t.isEmpty()) { draw(); return; }
      if (num && n == 0) { go(M_MAIN); return; }
      if (num && n == 1) { go(M_WIFI_PICK); return; }
      if (num && n == 2) { go(A_SSID); return; }
      if (num && n == 3) { passIsNew = false; go(A_PASS); return; }
      bad(); return;

    case M_WIFI_PICK:
      if (num && n == 0) { go(M_WIFI); return; }
      if (num && n >= 1 && n <= scanCount) { cfg.wifiSsid = scanned[n - 1]; passIsNew = true; go(A_PASS); return; }
      bad(); return;

    case A_SSID:
      if (t.isEmpty()) { go(M_WIFI); return; }
      cfg.wifiSsid = t.substring(0, 32);
      passIsNew = true;
      go(A_PASS);
      return;

    case A_PASS:
      if (in.isEmpty() && !passIsNew) { Serial.println(F("  Password kept.")); go(M_WIFI); return; }
      if (in.length() > 64) { Serial.println(F("  At most 64 characters.")); draw(); return; }
      cfg.wifiPass = in;                          // as typed, spaces included
      save();
      rejoin();
      go(M_WIFI);
      return;

    case M_AP:
      if (t.isEmpty()) { draw(); return; }
      if (num && n == 0) { go(M_MAIN); return; }
      if (num && n == 1) { go(A_AP_NAME); return; }
      if (num && n == 2) { go(A_AP_PASS); return; }
      bad(); return;

    case A_AP_NAME:
      if (t.length()) {
        if (t.length() > 32) { Serial.println(F("  At most 32 characters.")); draw(); return; }
        cfg.apSsid = t; save();
      }
      go(M_AP);
      return;

    case A_AP_PASS:
      if (in.length()) {
        if (in.length() < 8 || in.length() > 63) { Serial.println(F("  8 to 63 characters.")); draw(); return; }
        cfg.apPass = in; save();
      }
      go(M_AP);
      return;

    case M_DEVS:
      if (t.isEmpty()) { draw(); return; }
      if (num && n == 0) { go(M_MAIN); return; }
      if (t == "a" || t == "A") {
        devIdx = -1;
        for (uint8_t i = 0; i < MAX_DEVICES && devIdx < 0; i++) if (cfg.dev[i].url.isEmpty()) devIdx = i;
        if (devIdx < 0) { Serial.printf_P(PSTR("  All %u places are in use. Remove one first.\n"), MAX_DEVICES); draw(); return; }
        adding = true;
        go(A_DEV_URL);
        return;
      }
      if (num && n >= 1 && n <= MAX_DEVICES && cfg.dev[n - 1].url.length()) { devIdx = n - 1; go(M_DEV); return; }
      bad(); return;

    case M_DEV:
      if (t.isEmpty()) { draw(); return; }
      if (num && n == 0) { go(M_DEVS); return; }
      if (num && n == 1) { adding = false; go(A_DEV_NAME); return; }
      if (num && n == 2) { adding = false; go(A_DEV_URL); return; }
      if (num && n == 3) { adding = false; go(A_DEV_KIND); return; }
      if (num && n == 4) {
        if (cfg.dev[devIdx].kind != CK_WEB) { Serial.println(F("  Only web pages have a slow limit.")); draw(); return; }
        adding = false; go(A_DEV_SLOW); return;
      }
      if (num && n == 5) { cfg.dev[devIdx].enabled = !cfg.dev[devIdx].enabled; save(); draw(); return; }
      if (num && n == 6) {
        String detail;
        Status s = checkDevice(cfg.dev[devIdx], detail);
        Serial.printf_P(PSTR("  %s: %s\n"), statusName(s), detail.c_str());
        draw();
        return;
      }
      if (num && n == 7) {
        Serial.printf_P(PSTR("  Removed %s.\n"), cfg.dev[devIdx].name.c_str());
        silenceEnd();                               // the list changed
        cfg.dev[devIdx] = Device();
        lastStatus[devIdx] = ST_UNKNOWN;
        lastDetail[devIdx] = "";
        save();
        go(M_DEVS);
        return;
      }
      bad(); return;

    case A_DEV_URL:
      if (t.isEmpty()) { go(adding ? M_DEVS : M_DEV); return; }
      if (!t.startsWith("http://") && !t.startsWith("https://")) { Serial.println(F("  It must start with http:// or https://")); draw(); return; }
      cfg.dev[devIdx].url = t;
      if (adding) { go(A_DEV_NAME); return; }
      silenceEnd();                                 // another address: its old silence doesn't apply
      save();
      go(M_DEV);
      return;

    case A_DEV_NAME:
      t.replace("|", "");
      if (adding) {
        cfg.dev[devIdx].name = t.length() ? t.substring(0, 24) : String(F("Device ")) + String(devIdx + 1);
        go(A_DEV_KIND);
        return;
      }
      if (t.length()) { cfg.dev[devIdx].name = t.substring(0, 24); save(); }
      go(M_DEV);
      return;

    case A_DEV_KIND: {
      Device& d = cfg.dev[devIdx];
      if (t.isEmpty() && !adding) { go(M_DEV); return; }
      if (t.isEmpty()) n = 2, num = true;
      if (!num || n < 1 || n > CK_COUNT) { bad(); return; }
      d.kind = n == 1 ? CK_TEXT : n == 2 ? CK_WEB : CK_JSON;
      if (d.kind == CK_WEB) { go(A_DEV_SLOW); return; }
      d.slowMs = 0;
      finishDevice();
      return;
    }

    case A_DEV_SLOW:
      if (t.isEmpty()) n = 3000;
      else if (!parseInt(t, 0, 60000, n)) { Serial.println(F("  0 to 60000.")); draw(); return; }
      cfg.dev[devIdx].slowMs = n;
      finishDevice();
      return;

    case M_DISPLAY:
      if (t.isEmpty()) { draw(); return; }
      if (num && n == 0) { go(M_MAIN); return; }
      if (num && n == 1) { go(A_BRIGHT); return; }
      if (num && n == 2) { go(A_EVERY); return; }
      if (num && n == 3) { go(A_ROT); return; }
      if (num && n == 4) { go(A_WIRING); return; }
      if (num && n == 5) { displayTest(); draw(); return; }
      if (num && n == 6) { glitchHunt(); return; }
      if (num && n == 7) { go(A_BLINK); return; }
      if (num && n == 8) { go(A_CHECKLED); return; }
      if (num && n == 10) { go(A_RETRIES); return; }
      if (num && n == 9) {
        for (uint8_t k = 0; k < IND_COUNT; k++) indicationDefault(k, cfg.ind[k]);
        save();
        draw();
        return;
      }
      bad(); return;

    case A_BLINK: {
      if (t.isEmpty()) { go(M_DISPLAY); return; }
      int a = t.indexOf(' '), b = t.indexOf(' ', a + 1);
      long type = a > 0 ? t.substring(0, a).toInt() : 0;
      long on = b > a ? lround(t.substring(a + 1, b).toFloat() * 1000) : 0, off = b > a ? lround(t.substring(b + 1).toFloat() * 1000) : 0;
      if (type < 1 || type > BLINK_TYPES || on < 100 || on > 10000 || off < 100 || off > 10000) {
        Serial.println(F("  Like this: 2 0.5 0.5 (type 1 to 3, then 0.1 to 10 s on and off)."));
        draw();
        return;
      }
      cfg.blinks[type - 1].onMs = on;
      cfg.blinks[type - 1].offMs = off;
      save();
      go(M_DISPLAY);
      return;
    }

    case A_CHECKLED:
      if (t.isEmpty()) { go(M_DISPLAY); return; }
      if (!parseInt(t, 1, 2 + BLINK_TYPES, n)) { Serial.println(F("  1 to 5.")); draw(); return; }
      cfg.checkLed = n - 1;
      save();
      go(M_DISPLAY);
      return;

    case A_ROT: {
      static const int16_t ROT[] = {0, 90, 180, -90};
      if (t.isEmpty()) { go(M_DISPLAY); return; }
      if (!parseInt(t, 1, 4, n)) { Serial.println(F("  1 to 4.")); draw(); return; }
      cfg.rotation = ROT[n - 1]; displaySetRotation(cfg.rotation); save();
      go(M_DISPLAY);
      return;
    }

    case A_WIRING: {
      if (t.isEmpty()) { go(M_DISPLAY); return; }
      if (!parseInt(t, 1, 2, n)) { Serial.println(F("  1 or 2.")); draw(); return; }
      uint8_t w = n == 1 ? WIRING_SOLDERED : WIRING_WIRED;
      if (w == cfg.wiring) { go(M_DISPLAY); return; }
      cfg.wiring = w;
      save();
      Serial.println(F("  Restarting to use it..."));
      delay(100);
      ESP.restart();
      return;
    }

    case A_BRIGHT:
      if (t.isEmpty()) { go(M_DISPLAY); return; }
      if (!parseInt(t, 0, 15, n)) { Serial.println(F("  0 to 15.")); draw(); return; }
      cfg.brightness = n; displaySetBrightness(cfg.brightness); save();
      go(M_DISPLAY);
      return;

    case A_EVERY:
      if (t.isEmpty()) { go(M_DISPLAY); return; }
      if (!parseInt(t, 5, 3600, n)) { Serial.println(F("  5 to 3600.")); draw(); return; }
      cfg.checkEverySec = n; save();
      go(M_DISPLAY);
      return;

    case A_RETRIES:
      if (t.isEmpty()) { go(M_DISPLAY); return; }
      if (!parseInt(t, 0, 5, n)) { Serial.println(F("  0 to 5.")); draw(); return; }
      cfg.retries = n; save();
      go(M_DISPLAY);
      return;

    case M_UPD:
      if (t.isEmpty()) { draw(); return; }
      if (num && n == 0) { go(M_MAIN); return; }
      if (num && n == 1) { cfg.autoUpdate = !cfg.autoUpdate; save(); draw(); return; }
      if (num && n == 2) { go(A_HOUR); return; }
      if (num && n == 3) { go(A_TZ); return; }
      if (num && n == 4) { Serial.println(F("  Checking GitHub...")); Serial.println(String(F("  ")) + updateNow()); draw(); return; }
      if (num && n == 5) { go(M_VERSIONS); return; }
      bad(); return;

    case M_VERSIONS:
      if (t.isEmpty() || (num && n == 0)) { go(M_UPD); return; }
      if (!num || n < 1 || n > verCount) { Serial.println(F("  Not an option.")); Serial.print(F("Choose a version to install: ")); return; }
      verPick = n - 1;
      if (compareVersions(vers[verPick].tag, FW_VERSION) == 0) { Serial.println(F("  That one is installed.")); Serial.print(F("Choose a version to install: ")); return; }
      if (!vers[verPick].bin) { Serial.println(F("  That release has no HealthMon.bin.")); Serial.print(F("Choose a version to install: ")); return; }
      if (compareVersions(vers[verPick].tag, FW_VERSION) < 0) { go(A_VER_YES); return; }
      Serial.printf_P(PSTR("  Installing %s. The board restarts when it's done...\n"), vers[verPick].tag.c_str());
      Serial.println(String(F("  ")) + updateTo(vers[verPick].tag));
      go(M_UPD);
      return;

    case A_VER_YES:
      if (t == "YES") {
        Serial.printf_P(PSTR("  Installing %s. The board restarts when it's done...\n"), vers[verPick].tag.c_str());
        Serial.println(String(F("  ")) + updateTo(vers[verPick].tag));
      } else {
        Serial.println(F("  Nothing installed."));
      }
      go(M_UPD);
      return;

    case A_HOUR:
      if (t.isEmpty()) { go(M_UPD); return; }
      if (!parseInt(t, 0, 23, n)) { Serial.println(F("  0 to 23.")); draw(); return; }
      cfg.updateHour = n; save();
      go(M_UPD);
      return;

    case A_TZ:
      if (num && n == 0) { go(M_UPD); return; }
      if (num && n >= 1 && n <= TZ_COUNT) { cfg.tz = TZ_OPTIONS[n - 1].posix; timeSetup(); save(); go(M_UPD); return; }
      bad(); return;

    case M_TAPS:
      if (t.isEmpty()) { draw(); return; }
      if (num && n == 0) { go(M_MAIN); return; }
      if (num && n == 1) { cfg.tapOn = !cfg.tapOn; save(); tapApply(); draw(); return; }
      if (num && n == 2) { go(A_QUIET_MIN); return; }
      if (num && n == 3) { cfg.quietWorse = !cfg.quietWorse; save(); draw(); return; }
      if (num && n == 4) { cfg.quietRecover = !cfg.quietRecover; save(); draw(); return; }
      if (num && n == 5) { cfg.quietKeep = !cfg.quietKeep; save(); silenceSaveSetting(); draw(); return; }
      if (num && n == 6) {
        if (silenceActive()) silenceEnd();
        else if (!silenceStart()) Serial.println(F("  Nothing is failing right now."));
        draw();
        return;
      }
      if (num && n == 7) { showErrors(); draw(); return; }
      if (num && n == 8) { go(A_TAP_MIN); return; }
      if (num && n == 9) { tapLog = !tapLog; Serial.printf_P(PSTR("  Live knock log %s.\n"), onOff(tapLog)); draw(); return; }
      bad(); return;

    case A_TAP_MIN:
      if (t.isEmpty()) { go(M_TAPS); return; }
      if (!parseInt(t, 1, 500, n)) { Serial.println(F("  1 to 500.")); draw(); return; }
      cfg.tapMin = n; save(); tapApply();
      go(M_TAPS);
      return;

    case A_QUIET_MIN:
      if (t.isEmpty()) { go(M_TAPS); return; }
      if (!parseInt(t, 1, 1440, n)) { Serial.println(F("  1 to 1440.")); draw(); return; }
      cfg.quietMin = n; save();
      go(M_TAPS);
      return;

    case A_FACTORY:
      if (t == "YES") factoryReset();
      Serial.println(F("  Nothing erased."));
      go(M_MAIN);
      return;

    case A_WEBPASS:
      if (t == "YES") {
        setWebPassword("");
        save();
        Serial.println(F("  Password removed. Sign in with an empty password and choose a new one."));
      } else {
        Serial.println(F("  Password kept."));
      }
      go(M_MAIN);
      return;
  }
}

static bool masked() { return menu == A_PASS || menu == A_AP_PASS; }

// Draws the current menu once start-up is done. It keeps whatever menu or prompt is open: typing may already
// have started while the board was connecting.
void consoleBegin() {
  draw();
  for (char c : line) Serial.print(masked() ? '*' : c);      // what was typed so far
}

void consolePoll() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (c == '\n' && lastWasCR) { lastWasCR = false; continue; }   // CR LF counts once
      lastWasCR = c == '\r';
      Serial.println();
      String in = line;
      line = "";
      handle(in);
    } else if (c == 8 || c == 127) {                                 // backspace
      lastWasCR = false;
      if (line.length()) { line.remove(line.length() - 1); Serial.print(F("\b \b")); }
    } else if (c >= 32 && c < 127 && line.length() < 200) {
      lastWasCR = false;
      line += c;
      Serial.print(masked() ? '*' : c);                              // echo
    }
  }
}
