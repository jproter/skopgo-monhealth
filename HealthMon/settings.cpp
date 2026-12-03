// Settings kept in LittleFS (/settings.txt), one "key=value" per line.
// Devices: devN=<1|0>|<kind 0-2>|<slow ms>|<name>|<url>  (1.2 and older: devN=<1|0>|<name>|<url>, read as OK/ALARM text).
//
// Files written before 2.0 have no "wiring" line (those boards are wired) and no page password (their page asked for
// the hotspot password, so that becomes the page's password).
#include <LittleFS.h>
#include <bearssl/bearssl.h>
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

const char* wiringName(uint8_t w) {
  return w == WIRING_WIRED ? "wired (DIN D7, CS D6, CLK D5, Flash on D3)" : "D1 mini soldered (DIN D4, CS D3, CLK D2)";
}

String boardTag() {
  char tag[7];
  snprintf(tag, sizeof(tag), "%06X", ESP.getChipId());
  return tag;
}

static String clean(String s, bool noBar = false) {
  s.replace("\r", "");
  s.replace("\n", "");
  if (noBar) s.replace("|", "");
  s.trim();
  return s;
}

// ---------------------------------------------------------------- the page's password
// Kept as a salted SHA-256, hashed 2000 times so a copied settings file is slow to guess from.
static String hexOf(const uint8_t* b, size_t n) {
  static const char* H = "0123456789abcdef";
  String s;
  s.reserve(n * 2);
  for (size_t i = 0; i < n; i++) { s += H[b[i] >> 4]; s += H[b[i] & 15]; }
  return s;
}

static String hashOf(const String& salt, const String& pass) {
  uint8_t d[32];
  br_sha256_context c;
  br_sha256_init(&c);
  br_sha256_update(&c, salt.c_str(), salt.length());
  br_sha256_update(&c, pass.c_str(), pass.length());
  br_sha256_out(&c, d);
  for (int i = 0; i < 2000; i++) {
    br_sha256_init(&c);
    br_sha256_update(&c, d, sizeof(d));
    br_sha256_update(&c, salt.c_str(), salt.length());
    br_sha256_out(&c, d);
    if (i % 500 == 0) yield();
  }
  return hexOf(d, sizeof(d));
}

void setWebPassword(const String& pass) {
  if (pass.isEmpty()) { cfg.webSalt = ""; cfg.webHash = ""; return; }
  uint8_t salt[8];
  for (auto& b : salt) b = ESP.random() & 0xFF;
  cfg.webSalt = hexOf(salt, sizeof(salt));
  cfg.webHash = hashOf(cfg.webSalt, pass);
}

bool webPasswordOk(const String& pass) {
  if (cfg.webHash.isEmpty()) return pass.isEmpty();
  String h = hashOf(cfg.webSalt, pass);
  if (h.length() != cfg.webHash.length()) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < h.length(); i++) diff |= h[i] ^ cfg.webHash[i];
  return diff == 0;
}

// ---------------------------------------------------------------- the display's images for each result
void indicationDefault(uint8_t kind, Indication& out) {
  out = Indication();
  if (kind == IND_OK) {                             // a smiley, steady
    memcpy(out.on, SMILEY, 8);
  } else if (kind == IND_ALARM) {                   // a bell, its rays blinking
    out.blink = true;
    for (uint8_t r = 0; r < 8; r++) { out.on[r] = BELL[r] | BELL_RAYS[r]; out.off[r] = BELL[r]; }
  } else if (kind == IND_DOWN) {                    // an exclamation mark, flashing
    out.blink = true;
    memcpy(out.on, EXCLAMATION, 8);
  } else {                                          // start-up: a square on the outermost LEDs, steady
    out.on[0] = out.on[7] = 0xFF;
    for (uint8_t r = 1; r < 7; r++) out.on[r] = 0x81;
  }
}

String frameHex(const uint8_t f[8]) {
  char b[17];
  for (uint8_t r = 0; r < 8; r++) snprintf(b + r * 2, 3, "%02x", f[r]);
  return b;
}

bool frameFromHex(const String& hex, uint8_t f[8]) {
  if (hex.length() != 16) return false;
  uint8_t out[8];
  for (uint8_t r = 0; r < 8; r++) {
    char* end;
    char two[3] = {hex[r * 2], hex[r * 2 + 1], 0};
    out[r] = strtoul(two, &end, 16);
    if (*end || !isxdigit(two[0]) || !isxdigit(two[1])) return false;
  }
  memcpy(f, out, 8);
  return true;
}

// ---------------------------------------------------------------- load and save
void settingsDefaults() {
  cfg = Settings();
  cfg.apSsid = String(F("HealthMon-")) + boardTag();
  cfg.apPass = "healthmon";
  cfg.tz = TZ_OPTIONS[0].posix;
  for (uint8_t k = 0; k < IND_COUNT; k++) indicationDefault(k, cfg.ind[k]);
  struct { const char* name; const char* url; uint8_t kind; uint16_t slowMs; } const DEFAULT_DEVICES[] = {
    {"JOTA2",          "http://10.2.1.5:8000/api/monitor",           CK_TEXT, 0},
    {"SkopKD",         "http://10.2.1.2:8088/health?format=json",    CK_JSON, 0},
    {"LMM",            "https://lmm.skopgo.com/api/health",          CK_JSON, 0},
    {"RingCentral gw", "https://backupvai.duckdns.org:5136/health",  CK_WEB,  0},
    {"launchdoral.com", "https://launchdoral.com",                   CK_WEB,  3000},
    {"skopgo.com",     "https://skopgo.com",                         CK_WEB,  3000},
    {"n8n",            "http://10.0.2.153:5678/healthz",             CK_JSON, 0},
  };
  uint8_t i = 0;
  for (const auto& d : DEFAULT_DEVICES) {
    cfg.dev[i].enabled = true;
    cfg.dev[i].name = d.name;
    cfg.dev[i].url = d.url;
    cfg.dev[i].kind = d.kind;
    cfg.dev[i].slowMs = d.slowMs;
    i++;
  }
}

bool settingsLoad() {
  settingsDefaults();
  File f = LittleFS.open(FILE_NAME, "r");
  if (!f) return false;
  for (auto& d : cfg.dev) d = Device();            // the file holds the whole list
  cfg.wiring = WIRING_WIRED;                       // no "wiring" line: a board from before 2.0, which was wired
  bool hasWebLines = false;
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
    else if (k == "retries")     cfg.retries = constrain(v.toInt(), 0, 5);
    else if (k == "auto_update") cfg.autoUpdate = v == "1";
    else if (k == "update_hour") cfg.updateHour = constrain(v.toInt(), 0, 23);
    else if (k == "tz")          cfg.tz = v;
    else if (k == "wiring")      cfg.wiring = v.toInt() == WIRING_WIRED ? WIRING_WIRED : WIRING_SOLDERED;
    else if (k == "web_salt")    { cfg.webSalt = v; hasWebLines = true; }
    else if (k == "web_hash")    { cfg.webHash = v; hasWebLines = true; }
    else if (k == "tap_on")      cfg.tapOn = v == "1";
    else if (k == "check_led")   cfg.checkLed = constrain(v.toInt(), 0, 1 + BLINK_TYPES);
    else if (k.startsWith("blink") && k.length() == 6) {          // blinkN=<on ms>|<off ms>
      int i = k[5] - '1', bar = v.indexOf('|');
      if (i >= 0 && i < BLINK_TYPES && bar > 0) {
        cfg.blinks[i].onMs = constrain(v.substring(0, bar).toInt(), 100, 10000);
        cfg.blinks[i].offMs = constrain(v.substring(bar + 1).toInt(), 100, 10000);
      }
    } else if (k.startsWith("ind") && k.length() == 4) {          // indN=<blink 1|0>|<type 0-2>|<on hex>|<off hex>
      int i = k[3] - '0';
      if (i >= 0 && i < IND_COUNT && v.length() >= 37) {
        Indication in;
        in.blink = v[0] == '1';
        in.type = constrain(v[2] - '0', 0, BLINK_TYPES - 1);
        if (frameFromHex(v.substring(4, 20), in.on) && frameFromHex(v.substring(21, 37), in.off)) cfg.ind[i] = in;
      }
    }
    else if (k == "tap_min")     cfg.tapMin = constrain(v.toInt(), 1, 500);
    else if (k == "quiet_min")   cfg.quietMin = constrain(v.toInt(), 1, 1440);
    else if (k == "quiet_worse") cfg.quietWorse = v == "1";
    else if (k == "quiet_recover") cfg.quietRecover = v == "1";
    else if (k == "quiet_keep")  cfg.quietKeep = v == "1";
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
  if (!hasWebLines) {                              // from before 2.0: keep the login it had, and note the wiring
    setWebPassword(cfg.apPass);
    settingsSave();
  }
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
  f.printf("retries=%u\n", cfg.retries);
  f.printf("auto_update=%d\n", cfg.autoUpdate ? 1 : 0);
  f.printf("update_hour=%u\n", cfg.updateHour);
  f.printf("tz=%s\n", clean(cfg.tz).c_str());
  f.printf("wiring=%u\n", cfg.wiring);
  f.printf("web_salt=%s\n", cfg.webSalt.c_str());
  f.printf("web_hash=%s\n", cfg.webHash.c_str());
  f.printf("check_led=%u\n", cfg.checkLed);
  for (uint8_t i = 0; i < BLINK_TYPES; i++) f.printf("blink%u=%u|%u\n", i + 1, cfg.blinks[i].onMs, cfg.blinks[i].offMs);
  for (uint8_t i = 0; i < IND_COUNT; i++)
    f.printf("ind%u=%d|%u|%s|%s\n", i, cfg.ind[i].blink ? 1 : 0, cfg.ind[i].type, frameHex(cfg.ind[i].on).c_str(),
             frameHex(cfg.ind[i].off).c_str());
  f.printf("tap_on=%d\n", cfg.tapOn ? 1 : 0);
  f.printf("tap_min=%u\n", cfg.tapMin);
  f.printf("quiet_min=%u\n", cfg.quietMin);
  f.printf("quiet_worse=%d\n", cfg.quietWorse ? 1 : 0);
  f.printf("quiet_recover=%d\n", cfg.quietRecover ? 1 : 0);
  f.printf("quiet_keep=%d\n", cfg.quietKeep ? 1 : 0);
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (d.url.isEmpty()) continue;
    f.printf("dev%u=%d|%u|%u|%s|%s\n", i, d.enabled ? 1 : 0, d.kind, d.slowMs, clean(d.name, true).c_str(), clean(d.url).c_str());
  }
  f.close();
  return true;
}

void factoryReset() {
  Serial.println(F("\nFactory reset: erasing every setting and restarting"));
  LittleFS.remove(FILE_NAME);
  LittleFS.remove("/silence.txt");
  webSessionsClear();
  historyClear();
  for (uint8_t i = 0; i < 3; i++) {             // three full blinks: it's done
    displayAll(true);
    delay(250);
    displayAll(false);
    delay(250);
  }
  ESP.restart();
  while (true) delay(100);
}
