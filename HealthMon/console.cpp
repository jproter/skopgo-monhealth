// Serial console (115200 baud), always listening: while monitoring, in the setup portal and during start-up.
// Every setting of the setup page can be read and changed here. Changes are saved at once. Type "help".
#include <ESP8266WiFi.h>
#include <LittleFS.h>
#include "app.h"

static String line;
static bool lastWasCR = false;

static void prompt() { Serial.print(F("> ")); }

static void help() {
  Serial.print(F(
    "\nHealthMon " FW_VERSION " serial console. Settings are saved as soon as they change.\n"
    "  help                     this list\n"
    "  status                   version, Wi-Fi, time, last result of each device\n"
    "  show                     all settings\n"
    "  set wifi <name>          router to join (the rest of the line, spaces allowed)\n"
    "  set pass <password>      router password (nothing after 'pass' = open network)\n"
    "  set ap <name>            setup hotspot name\n"
    "  set appass <password>    setup hotspot password (8 or more characters)\n"
    "  set bright <0-15>        display brightness\n"
    "  set every <5-3600>       seconds between checks\n"
    "  set auto <on|off>        daily automatic update\n"
    "  set hour <0-23>          hour of the daily update check\n"
    "  set tz <number|POSIX>    time zone: a number from 'tz', or a POSIX TZ string\n"
    "  tz                       list the time zones\n"
    "  dev                      list the monitored devices\n"
    "  dev <1-10> url <url>     set a device's URL (http:// or https://)\n"
    "  dev <1-10> name <name>   set a device's name\n"
    "  dev <1-10> on|off        monitor it or not\n"
    "  dev <1-10> clear         remove it\n"
    "  scan                     list nearby Wi-Fi networks\n"
    "  check                    ask every saved device now\n"
    "  update                   install the latest GitHub release if it's newer\n"
    "  setup                    open the setup hotspot now\n"
    "  restart                  restart the board\n"
    "  factory confirm          erase all settings and restart\n"));
}

static const char* onOff(bool b) { return b ? "on" : "off"; }
static const char* secret(const String& s) { return s.length() ? "(set)" : "(none)"; }

static String tzLabel() {
  for (uint8_t i = 0; i < TZ_COUNT; i++)
    if (cfg.tz == TZ_OPTIONS[i].posix) return TZ_OPTIONS[i].label;
  return cfg.tz;
}

static void listDevices() {
  bool any = false;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (d.url.isEmpty()) continue;
    any = true;
    Serial.printf("  %2u  [%s]  %-16s %s\n", i + 1, d.enabled ? "on " : "off", d.name.c_str(), d.url.c_str());
  }
  if (!any) Serial.println(F("  (no devices)"));
}

static void show() {
  Serial.printf("  wifi    %s\n  pass    %s\n", cfg.wifiSsid.c_str(), secret(cfg.wifiPass));
  Serial.printf("  ap      %s\n  appass  %s\n", cfg.apSsid.c_str(), secret(cfg.apPass));
  Serial.printf("  bright  %u\n  every   %u s\n", cfg.brightness, cfg.checkEverySec);
  Serial.printf("  auto    %s\n  hour    %02u:00\n  tz      %s\n", onOff(cfg.autoUpdate), cfg.updateHour, tzLabel().c_str());
  Serial.println(F("  devices:"));
  listDevices();
}

static void status() {
  Serial.printf("  firmware  %s\n", FW_VERSION);
  Serial.printf("  mode      %s\n", consoleInPortal ? "setup hotspot" : "monitoring");
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("  wifi      connected to %s, %s, %d dBm\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
  else
    Serial.printf("  wifi      not connected%s\n", cfg.wifiSsid.isEmpty() ? " (no network saved)" : "");
  Serial.printf("  time      %s\n", localTimeText().c_str());
  Serial.printf("  overall   %s\n", statusName(overallStatus));
  Serial.printf("  update    %s\n", updateLastResult().c_str());
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (d.url.isEmpty()) continue;
    Serial.printf("  %2u %-16s %-6s %s\n", i + 1, d.name.c_str(), d.enabled ? statusName(lastStatus[i]) : "off",
                  d.enabled ? lastDetail[i].c_str() : "not monitored");
  }
}

static void save() {
  Serial.println(settingsSave() ? F("  saved") : F("  could not write the settings file"));
}

static void rejoin() {
  if (cfg.wifiSsid.isEmpty()) return;
  WiFi.disconnect();
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  Serial.printf("  joining %s\n", cfg.wifiSsid.c_str());
}

// "word rest of line" -> word, rest
static void split(const String& s, String& head, String& rest) {
  int sp = s.indexOf(' ');
  head = sp < 0 ? s : s.substring(0, sp);
  rest = sp < 0 ? String() : s.substring(sp + 1);
  head.toLowerCase();
}

static bool parseInt(const String& v, long lo, long hi, long& out) {
  String t = v;
  t.trim();
  if (t.isEmpty()) return false;
  for (char c : t) if (!isDigit(c)) return false;
  out = t.toInt();
  return out >= lo && out <= hi;
}

static void doSet(const String& args) {
  String key, val;
  split(args, key, val);
  long n;
  if (key == "wifi") {
    val.trim();
    if (val.isEmpty()) { Serial.println(F("  give a network name")); return; }
    cfg.wifiSsid = val; save(); rejoin();
  } else if (key == "pass") {
    cfg.wifiPass = val; save(); rejoin();
  } else if (key == "ap") {
    val.trim();
    if (val.isEmpty() || val.length() > 32) { Serial.println(F("  1 to 32 characters")); return; }
    cfg.apSsid = val; save(); Serial.println(F("  used at the next setup"));
  } else if (key == "appass") {
    if (val.length() < 8 || val.length() > 63) { Serial.println(F("  8 to 63 characters")); return; }
    cfg.apPass = val; save(); Serial.println(F("  used at the next setup"));
  } else if (key == "bright") {
    if (!parseInt(val, 0, 15, n)) { Serial.println(F("  0 to 15")); return; }
    cfg.brightness = n; displaySetBrightness(cfg.brightness); save();
  } else if (key == "every") {
    if (!parseInt(val, 5, 3600, n)) { Serial.println(F("  5 to 3600 seconds")); return; }
    cfg.checkEverySec = n; save();
  } else if (key == "auto") {
    val.trim(); val.toLowerCase();
    if (val != "on" && val != "off") { Serial.println(F("  on or off")); return; }
    cfg.autoUpdate = val == "on"; save();
  } else if (key == "hour") {
    if (!parseInt(val, 0, 23, n)) { Serial.println(F("  0 to 23")); return; }
    cfg.updateHour = n; save();
  } else if (key == "tz") {
    val.trim();
    if (parseInt(val, 1, TZ_COUNT, n)) cfg.tz = TZ_OPTIONS[n - 1].posix;
    else if (val.length()) cfg.tz = val;
    else { Serial.println(F("  give a number from 'tz' or a POSIX TZ string")); return; }
    timeSetup(); save();
    Serial.printf("  time zone %s\n", tzLabel().c_str());
  } else {
    Serial.println(F("  unknown setting; type help"));
  }
}

static void doDev(const String& args) {
  if (args.isEmpty()) { listDevices(); return; }
  String num, rest, what, val;
  split(args, num, rest);
  long n;
  if (!parseInt(num, 1, MAX_DEVICES, n)) { Serial.printf("  device number 1 to %u\n", MAX_DEVICES); return; }
  Device& d = cfg.dev[n - 1];
  split(rest, what, val);
  val.trim();
  if (what == "url") {
    if (!val.startsWith("http://") && !val.startsWith("https://")) { Serial.println(F("  the URL must start with http:// or https://")); return; }
    bool fresh = d.url.isEmpty();
    d.url = val;
    if (fresh) { d.enabled = true; if (d.name.isEmpty()) d.name = "Device " + String(n); }
  } else if (what == "name") {
    if (d.url.isEmpty()) { Serial.println(F("  set its url first")); return; }
    val.replace("|", "");
    if (val.isEmpty()) { Serial.println(F("  give a name")); return; }
    d.name = val.substring(0, 24);
  } else if (what == "on" || what == "off") {
    if (d.url.isEmpty()) { Serial.println(F("  set its url first")); return; }
    d.enabled = what == "on";
  } else if (what == "clear") {
    d = Device();
  } else {
    Serial.println(F("  dev <n> url|name|on|off|clear"));
    return;
  }
  save();
  listDevices();
}

static void doCheck() {
  bool any = false;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (d.url.isEmpty()) continue;
    any = true;
    String detail;
    Status s = checkDevice(d, detail);
    Serial.printf("  %2u %-16s %-6s %s%s\n", i + 1, d.name.c_str(), statusName(s), detail.c_str(), d.enabled ? "" : "  (not monitored)");
  }
  if (!any) Serial.println(F("  (no devices)"));
}

static void doScan() {
  Serial.println(F("  scanning..."));
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++) Serial.printf("  %4d dBm  %s%s\n", WiFi.RSSI(i), WiFi.SSID(i).c_str(), WiFi.encryptionType(i) == ENC_TYPE_NONE ? "  (open)" : "");
  if (n <= 0) Serial.println(F("  none found"));
  WiFi.scanDelete();
}

static void run(String cmd) {
  cmd.trim();
  if (cmd.isEmpty()) return;
  String word, rest;
  split(cmd, word, rest);
  if (word == "help" || word == "?") help();
  else if (word == "status") status();
  else if (word == "show") show();
  else if (word == "set") doSet(rest);
  else if (word == "dev") { rest.trim(); doDev(rest); }
  else if (word == "tz") { for (uint8_t i = 0; i < TZ_COUNT; i++) Serial.printf("  %u  %s\n", i + 1, TZ_OPTIONS[i].label); }
  else if (word == "scan") doScan();
  else if (word == "check") doCheck();
  else if (word == "update") Serial.println("  " + updateNow());
  else if (word == "setup") {
    if (consoleInPortal) Serial.println(F("  the setup hotspot is already open"));
    else portalRun();
  }
  else if (word == "restart") { Serial.println(F("  restarting")); delay(100); ESP.restart(); }
  else if (word == "factory") {
    rest.trim();
    if (rest != "confirm") { Serial.println(F("  type 'factory confirm' to erase all settings")); return; }
    LittleFS.remove("/settings.txt");
    Serial.println(F("  settings erased, restarting"));
    delay(100);
    ESP.restart();
  }
  else Serial.println(F("  unknown command; type help"));
}

void consoleBegin() {
  Serial.println(F("Serial console ready. Type help."));
  prompt();
}

void consolePoll() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (c == '\n' && lastWasCR) { lastWasCR = false; continue; }   // CR LF counts once
      lastWasCR = c == '\r';
      Serial.println();
      String cmd = line;
      line = "";
      run(cmd);
      prompt();
    } else if (c == 8 || c == 127) {                                 // backspace
      lastWasCR = false;
      if (line.length()) { line.remove(line.length() - 1); Serial.print(F("\b \b")); }
    } else if (c >= 32 && c < 127 && line.length() < 200) {
      lastWasCR = false;
      line += c;
      Serial.print(c);                                               // echo
    }
  }
}
