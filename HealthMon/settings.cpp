// Settings kept in LittleFS (/settings.txt), one "key=value" per line.
// Devices: devN=<1|0>|<kind 0-2>|<slow ms>|<name>|<url>  (1.2 and older: devN=<1|0>|<name>|<url>, read as OK/ALARM text).
#include <LittleFS.h>
#include "app.h"

Settings cfg;

const TzOption TZ_OPTIONS[] = {
  {"New York (Eastern)",      "EST5EDT,M3.2.0,M11.1.0"},
  {"Chicago (Central)",       "CST6CDT,M3.2.0,M11.1.0"},
  {"Denver (Mountain)",       "MST7MDT,M3.2.0,M11.1.0"},
  {"Phoenix (no DST)",        "MST7"},
  {"Los Angeles (Pacific)",   "PST8PDT,M3.2.0,M11.1.0"},
  {"Sao Paulo",               "<-03>3"},
  {"UTC",                     "UTC0"},
};
const uint8_t TZ_COUNT = sizeof(TZ_OPTIONS) / sizeof(TZ_OPTIONS[0]);

static const char* FILE_NAME = "/settings.txt";

static String clean(String s, bool noBar = false) {
  s.replace("\r", "");
  s.replace("\n", "");
  if (noBar) s.replace("|", "");
  s.trim();
  return s;
}

void settingsDefaults() {
  cfg = Settings();
  char tag[7];
  snprintf(tag, sizeof(tag), "%06X", ESP.getChipId());
  cfg.apSsid = String("HealthMon-") + tag;
  cfg.apPass = "healthmon";
  cfg.tz = TZ_OPTIONS[0].posix;
  cfg.dev[0].enabled = true;
  cfg.dev[0].name = "JOTA2";
  cfg.dev[0].url = "http://10.2.1.5:8000/api/monitor";
}

bool settingsLoad() {
  settingsDefaults();
  File f = LittleFS.open(FILE_NAME, "r");
  if (!f) return false;
  for (auto& d : cfg.dev) d = Device();            // the file holds the whole list
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.replace("\r", "");
    int eq = line.indexOf('=');
    if (eq <= 0) continue;
    String k = line.substring(0, eq), v = line.substring(eq + 1);
    if      (k == "wifi_ssid")   cfg.wifiSsid = v;
    else if (k == "wifi_pass")   cfg.wifiPass = v;
    else if (k == "ap_ssid")     cfg.apSsid = v;
    else if (k == "ap_pass")     cfg.apPass = v;
    else if (k == "brightness")  cfg.brightness = constrain(v.toInt(), 0, 15);
    else if (k == "rotation")    cfg.rotation = rotationDegrees(v.toInt());
    else if (k == "check_every") cfg.checkEverySec = constrain(v.toInt(), 5, 3600);
    else if (k == "auto_update") cfg.autoUpdate = v == "1";
    else if (k == "update_hour") cfg.updateHour = constrain(v.toInt(), 0, 23);
    else if (k == "tz")          cfg.tz = v;
    else if (k.startsWith("dev")) {
      int i = k.substring(3).toInt();
      int b[4], n = 0;
      for (int p = v.indexOf('|'); p >= 0 && n < 4; p = v.indexOf('|', p + 1)) b[n++] = p;
      if (i < 0 || i >= MAX_DEVICES || n < 2) continue;
      Device& d = cfg.dev[i];
      d.enabled = v.substring(0, b[0]) == "1";
      if (n == 4) {                                   // current format
        d.kind = constrain(v.substring(b[0] + 1, b[1]).toInt(), 0, CK_COUNT - 1);
        d.slowMs = constrain(v.substring(b[1] + 1, b[2]).toInt(), 0, 60000);
        d.name = v.substring(b[2] + 1, b[3]);
        d.url = v.substring(b[3] + 1);
      } else {                                        // 1.2 and older
        d.kind = CK_TEXT;
        d.name = v.substring(b[0] + 1, b[1]);
        d.url = v.substring(b[1] + 1);
      }
    }
  }
  f.close();
  if (cfg.apSsid.isEmpty()) cfg.apSsid = "HealthMon";
  if (cfg.tz.isEmpty()) cfg.tz = TZ_OPTIONS[0].posix;
  return true;
}

bool settingsSave() {
  File f = LittleFS.open(FILE_NAME, "w");
  if (!f) return false;
  f.printf("wifi_ssid=%s\n", clean(cfg.wifiSsid).c_str());
  f.printf("wifi_pass=%s\n", clean(cfg.wifiPass).c_str());
  f.printf("ap_ssid=%s\n", clean(cfg.apSsid).c_str());
  f.printf("ap_pass=%s\n", clean(cfg.apPass).c_str());
  f.printf("brightness=%u\n", cfg.brightness);
  f.printf("rotation=%d\n", cfg.rotation);
  f.printf("check_every=%u\n", cfg.checkEverySec);
  f.printf("auto_update=%d\n", cfg.autoUpdate ? 1 : 0);
  f.printf("update_hour=%u\n", cfg.updateHour);
  f.printf("tz=%s\n", clean(cfg.tz).c_str());
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (d.url.isEmpty()) continue;
    f.printf("dev%u=%d|%u|%u|%s|%s\n", i, d.enabled ? 1 : 0, d.kind, d.slowMs, clean(d.name, true).c_str(), clean(d.url).c_str());
  }
  f.close();
  return true;
}
