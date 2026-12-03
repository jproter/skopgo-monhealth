// The settings page (webpage.h) and the JSON API behind it, served in two ways:
//
//  - Setup hotspot (portalRun): the board opens its own hotspot (cfg.apSsid) and serves the page at
//    http://192.168.4.1 (any address typed while joined redirects there). It also joins the saved router, so devices
//    and updates can be tested. Opened by RST pressed twice, the serial menu, Flash at start-up (wired NodeMCU), or
//    by itself when there's no Wi-Fi.
//  - While monitoring (webBegin(false) + webPoll): the same page at the board's own IP on the router.
//
// Both ask for the page's password and then keep a session cookie. The sign-ins are also kept in the RTC memory, so a
// restart (an update, a crash, RST, the page's Restart) doesn't sign anyone out; only a power cut does. A board with no password yet takes an empty one
// at the first sign-in and has to set a password before anything else. Every POST needs the header "X-HM: 1", which
// a page on another site can't send, so it can't change settings through a signed-in browser.
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <DNSServer.h>
#include <WiFiUdp.h>
#include <Updater.h>
#include "app.h"
#include "webpage.h"

static ESP8266WebServer server(80);
static DNSServer dns;
static bool hotspot = false;            // serving the setup hotspot (true) or the router network (false)
static bool serverStarted = false;
static PortalReason portalWhy = PORTAL_ASKED;
static uint32_t lastHit = 0;
static bool pendingUpdate = false, pendingRestart = false, pendingFactory = false, pendingTest = false;
static RestartWhy pendingWhy = WHY_PAGE;
static uint32_t pendingAt = 0;
static String pendingInstall;           // a release chosen on the page, installed from webPoll
bool consoleInPortal = false;

static const uint32_t IDLE_RESTART_MS  = 10UL * 60UL * 1000UL;  // hotspot with no page use for 10 min: restart
static const uint32_t BACK_ONLINE_MS   = 60UL * 1000UL;         // opened for lack of Wi-Fi, Wi-Fi is back, page idle 1 min
static const uint32_t SESSION_IDLE_MS  = 8UL * 3600UL * 1000UL; // signed out after 8 h without using the page
static const uint8_t  MAX_SESSIONS     = 6;
static const uint8_t  MAX_FAILURES     = 5;                     // wrong passwords in a row before a 30 s pause
static const uint32_t LOCKOUT_MS       = 30000;
static const size_t   MIN_PASSWORD     = 6;

// ---------------------------------------------------------------- JSON helpers
static String js(const String& s) {
  String o;
  o.reserve(s.length() + 4);
  o += '"';
  for (char c : s) {
    switch (c) {
      case '"':  o += F("\\\""); break;
      case '\\': o += F("\\\\"); break;
      case '\n': o += F("\\n"); break;
      case '\r': break;
      case '\t': o += F("\\t"); break;
      default:
        if ((uint8_t)c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
        else o += c;
    }
  }
  o += '"';
  return o;
}

static const char* jb(bool b) { return b ? "true" : "false"; }

String jsonString(const String& s) { return js(s); }

static void sendJson(int code, const String& body) {
  server.sendHeader(F("Cache-Control"), F("no-store"));
  server.send(code, F("application/json"), body);
}

static void ok(const String& message = String()) {
  sendJson(200, message.length() ? String(F("{\"ok\":true,\"message\":")) + js(message) + "}" : String(F("{\"ok\":true}")));
}

static void fail(int code, const String& error, const char* name = "") {
  sendJson(code, String(F("{\"ok\":false,\"error\":")) + js(error) + ",\"code\":\"" + name + "\"}");
}

// ---------------------------------------------------------------- sessions
struct WebSession { String token; uint32_t lastUse = 0; };
static WebSession sessions[MAX_SESSIONS];
static int8_t current = -1;             // the session of the request being handled
static uint8_t failures = 0;
static uint32_t lastFailAt = 0;

static String cookieToken() {
  String c = server.header("Cookie");
  int at = c.indexOf("hm_session=");
  if (at < 0) return String();
  at += 11;
  int end = c.indexOf(';', at);
  String t = c.substring(at, end < 0 ? c.length() : end);
  t.trim();
  return t;
}

// ---- kept in the RTC memory: blocks 32-57, after button.cpp's note (16-23) and before the OTA updater's (64 and up)
static const uint32_t RTC_SESS_BLOCK = 32;
static const uint32_t RTC_SESS_MAGIC = 0x484D5331;   // "HMS1"
struct RtcSessions { uint32_t magic; uint32_t check; uint8_t tok[MAX_SESSIONS][16]; };

static uint32_t sessCheck(const RtcSessions& r) {
  uint32_t h = 2166136261u;
  const uint8_t* p = &r.tok[0][0];
  for (size_t i = 0; i < sizeof(r.tok); i++) h = (h ^ p[i]) * 16777619u;
  return h ^ r.magic;
}

static void sessionsSave() {
  RtcSessions r;
  memset(&r, 0, sizeof(r));
  r.magic = RTC_SESS_MAGIC;
  for (uint8_t i = 0; i < MAX_SESSIONS; i++) {
    const String& t = sessions[i].token;
    if (t.length() != 32) continue;
    for (uint8_t b = 0; b < 16; b++) r.tok[i][b] = strtoul(t.substring(b * 2, b * 2 + 2).c_str(), nullptr, 16);
  }
  r.check = sessCheck(r);
  ESP.rtcUserMemoryWrite(RTC_SESS_BLOCK, (uint32_t*)&r, sizeof(r));
}

static void sessionsLoad() {
  RtcSessions r;
  if (!ESP.rtcUserMemoryRead(RTC_SESS_BLOCK, (uint32_t*)&r, sizeof(r)) || r.magic != RTC_SESS_MAGIC || r.check != sessCheck(r)) return;
  uint32_t now = millis();
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAX_SESSIONS; i++) {
    bool any = false;
    for (uint8_t b = 0; b < 16; b++) any |= r.tok[i][b] != 0;
    if (!any) continue;
    char hex[33];
    for (uint8_t b = 0; b < 16; b++) snprintf(hex + b * 2, 3, "%02x", r.tok[i][b]);
    sessions[i].token = hex;
    sessions[i].lastUse = now;                     // their idle time starts again from this start-up
    n++;
  }
  if (n) Serial.printf_P(PSTR("Settings page: %u sign-in%s kept from before the restart\n"), n, n == 1 ? "" : "s");
}

void webSessionsClear() {
  for (auto& s : sessions) s.token = "";
  sessionsSave();
}

static int8_t findSession() {
  String t = cookieToken();
  if (t.length() != 32) return -1;
  uint32_t now = millis();
  for (int8_t i = 0; i < MAX_SESSIONS; i++) {
    if (sessions[i].token.isEmpty() || sessions[i].token != t) continue;
    if (now - sessions[i].lastUse > SESSION_IDLE_MS) { sessions[i].token = ""; sessionsSave(); return -1; }
    sessions[i].lastUse = now;
    return i;
  }
  return -1;
}

static void startSession() {
  int8_t slot = 0;
  for (int8_t i = 0; i < MAX_SESSIONS; i++) {
    if (sessions[i].token.isEmpty()) { slot = i; break; }
    if (sessions[i].lastUse < sessions[slot].lastUse) slot = i;   // all in use: replace the oldest
  }
  String t;
  for (uint8_t i = 0; i < 4; i++) { char b[9]; snprintf(b, sizeof(b), "%08x", ESP.random()); t += b; }
  sessions[slot].token = t;
  sessions[slot].lastUse = millis();
  current = slot;
  sessionsSave();
  // Max-Age: a phone's browser keeps it when it closes the tab; the board signs it out after 8 h unused anyway.
  server.sendHeader(F("Set-Cookie"), String(F("hm_session=")) + t + F("; Path=/; Max-Age=28800; HttpOnly; SameSite=Strict"));
}

static void endSessions(int8_t keep) {
  for (int8_t i = 0; i < MAX_SESSIONS; i++) if (i != keep) sessions[i].token = "";
  sessionsSave();
}

static bool fromThisPage() { return server.header("X-HM") == "1"; }

// A signed-in request; with forPassword it may come before a password is set (that's how the first one is set).
static bool guard(bool forPassword = false) {
  lastHit = millis();
  if (server.method() == HTTP_POST && !fromThisPage()) { fail(403, F("Request refused"), "origin"); return false; }
  current = findSession();
  if (current < 0) { fail(401, F("Please sign in"), "login"); return false; }
  if (!forPassword && cfg.webHash.isEmpty()) { fail(403, F("Set a password first"), "set_password"); return false; }
  return true;
}

// ---------------------------------------------------------------- the page and the public answers
static void handlePage() {
  lastHit = millis();
  server.sendHeader(F("Cache-Control"), F("no-cache"));
  server.send_P(200, PSTR("text/html; charset=utf-8"), PAGE_HTML, sizeof(PAGE_HTML) - 1);
}

static void handleInfo() {
  String j = F("{\"ok\":true,\"fw\":\"" FW_VERSION "\",\"tag\":");
  j += js(boardTag());
  j += F(",\"mode\":");
  j += hotspot ? F("\"hotspot\"") : F("\"network\"");
  j += F(",\"firstAccess\":");
  j += jb(cfg.webHash.isEmpty());
  j += F(",\"wiring\":");
  j += cfg.wiring;
  j += F(",\"ap\":");
  j += js(cfg.apSsid);
  j += F(",\"taps\":");
  j += jb(cfg.tapOn);
  j += F(",\"quietMin\":");
  j += cfg.quietMin;
  j += '}';
  sendJson(200, j);
}

static void handleLogin() {
  lastHit = millis();
  if (!fromThisPage()) { fail(403, F("Request refused"), "origin"); return; }
  uint32_t now = millis();
  if (failures >= MAX_FAILURES && now - lastFailAt < LOCKOUT_MS) {
    fail(429, F("Too many wrong passwords. Wait 30 seconds and try again."), "locked");
    return;
  }
  if (!webPasswordOk(server.arg("password"))) {
    if (failures < 250) failures++;
    lastFailAt = now;
    fail(401, cfg.webHash.isEmpty() ? F("No password is set yet: leave the field empty.") : F("Wrong password."), "wrong");
    return;
  }
  failures = 0;
  startSession();
  sendJson(200, String(F("{\"ok\":true,\"mustSet\":")) + jb(cfg.webHash.isEmpty()) + '}');
}

static void handleLogout() {
  if (!fromThisPage()) { fail(403, F("Request refused"), "origin"); return; }
  int8_t s = findSession();
  if (s >= 0) { sessions[s].token = ""; sessionsSave(); }
  server.sendHeader(F("Set-Cookie"), F("hm_session=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict"));
  ok();
}

// ---------------------------------------------------------------- state
static void indJson(String& j, const Indication& in) {
  j += F("{\"blink\":");
  j += jb(in.blink);
  j += F(",\"type\":");
  j += in.type;
  j += F(",\"on\":\"");
  j += frameHex(in.on);
  j += F("\",\"off\":\"");
  j += frameHex(in.off);
  j += F("\"}");
}

static String stateJson() {
  bool joined = WiFi.status() == WL_CONNECTED;
  String j;
  j.reserve(4096);
  j += F("{\"ok\":true,\"fw\":\"" FW_VERSION "\",\"tag\":");
  j += js(boardTag());
  j += F(",\"mode\":");
  j += hotspot ? F("\"hotspot\"") : F("\"network\"");
  j += F(",\"reason\":");
  j += portalWhy == PORTAL_NO_WIFI ? F("\"no_wifi\"") : F("\"asked\"");
  j += F(",\"uptime\":");
  j += millis() / 1000;
  j += F(",\"reset\":");
  j += js(ESP.getResetReason());
  j += F(",\"tlsPeak\":");
  j += tlsStackPeak();
  j += F(",\"tlsSize\":");
  j += tlsStackSize();
  j += F(",\"heap\":");
  j += ESP.getFreeHeap();
  j += F(",\"heapMax\":");
  j += ESP.getMaxFreeBlockSize();
  j += F(",\"time\":");
  j += js(localTimeText());
  j += F(",\"wiring\":");
  j += cfg.wiring;
  j += F(",\"wifi\":{\"ssid\":");
  j += js(cfg.wifiSsid);
  j += F(",\"hasPass\":");
  j += jb(cfg.wifiPass.length());
  j += F(",\"connected\":");
  j += jb(joined);
  j += F(",\"ip\":");
  j += js(joined ? WiFi.localIP().toString() : String());
  j += F(",\"rssi\":");
  j += joined ? String(WiFi.RSSI()) : String(F("null"));
  j += F("},\"ap\":{\"ssid\":");
  j += js(cfg.apSsid);
  j += F("},\"overall\":");
  j += js(statusName(overallStatus));
  j += F(",\"lastCheck\":");
  j += lastCheckAt ? String((millis() - lastCheckAt) / 1000) : String(F("null"));
  j += F(",\"every\":");
  j += cfg.checkEverySec;
  j += F(",\"retries\":");
  j += cfg.retries;
  j += F(",\"devices\":[");
  bool first = true;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (d.url.isEmpty()) continue;
    if (!first) j += ',';
    first = false;
    j += F("{\"name\":");
    j += js(d.name);
    j += F(",\"url\":");
    j += js(d.url);
    j += F(",\"on\":");
    j += jb(d.enabled);
    j += F(",\"kind\":");
    j += d.kind;
    j += F(",\"slow\":");
    j += d.slowMs;
    j += F(",\"status\":");
    j += js(d.enabled ? statusName(lastStatus[i]) : "off");
    j += F(",\"detail\":");
    j += js(d.enabled ? lastDetail[i] : String());
    j += F(",\"quiet\":");
    j += jb(d.enabled && silenceHides(i, lastStatus[i]));
    j += '}';
  }
  j += F("],\"kinds\":[");
  for (uint8_t k = 0; k < CK_COUNT; k++) {
    if (k) j += ',';
    j += js(checkKindName(k));
  }
  j += F("],\"display\":{\"bright\":");
  j += cfg.brightness;
  j += F(",\"rotation\":");
  j += cfg.rotation;
  j += F(",\"checkLed\":");
  j += cfg.checkLed;
  j += F(",\"blinks\":[");
  for (uint8_t i = 0; i < BLINK_TYPES; i++) {
    if (i) j += ',';
    j += '[';
    j += cfg.blinks[i].onMs;
    j += ',';
    j += cfg.blinks[i].offMs;
    j += ']';
  }
  j += F("],\"ind\":[");
  for (uint8_t k = 0; k < IND_COUNT; k++) {
    if (k) j += ',';
    indJson(j, cfg.ind[k]);
  }
  j += F("],\"indDefault\":[");
  for (uint8_t k = 0; k < IND_COUNT; k++) {
    if (k) j += ',';
    Indication d;
    indicationDefault(k, d);
    indJson(j, d);
  }
  j += ']';
  j += F("},\"taps\":{\"on\":");
  j += jb(cfg.tapOn);
  j += F(",\"pins\":");
  j += js(tapPinsText());
  j += F(",\"last\":");
  j += tapLastCount();
  j += F(",\"ago\":");
  j += tapLastAgoSec();
  j += F(",\"strength\":");
  j += cfg.tapMin;
  j += F(",\"min\":");
  j += cfg.quietMin;
  j += F(",\"worse\":");
  j += jb(cfg.quietWorse);
  j += F(",\"recover\":");
  j += jb(cfg.quietRecover);
  j += F(",\"keep\":");
  j += jb(cfg.quietKeep);
  j += F("},\"quiet\":{\"on\":");
  j += jb(silenceActive());
  j += F(",\"hiding\":");
  j += silenceHidingCount();
  j += F(",\"left\":");
  j += silenceLeftSec();
  j += F(",\"until\":");
  j += js(silenceUntilText());
  j += F("},\"updates\":{\"auto\":");
  j += jb(cfg.autoUpdate);
  j += F(",\"hour\":");
  j += cfg.updateHour;
  j += F(",\"tz\":");
  j += js(cfg.tz);
  j += F(",\"last\":");
  j += js(updateLastResult());
  j += F(",\"seq\":");
  j += updateResultSeq();
  j += F(",\"repo\":\"" UPDATE_REPO "\"");
  j += F("},\"tzs\":[");
  for (uint8_t i = 0; i < TZ_COUNT; i++) {
    if (i) j += ',';
    j += F("{\"label\":");
    j += js(TZ_OPTIONS[i].label);
    j += F(",\"posix\":");
    j += js(TZ_OPTIONS[i].posix);
    j += '}';
  }
  j += F("]}");
  return j;
}

static void handleState() {
  if (!guard()) return;
  sendJson(200, stateJson());
}

// ---------------------------------------------------------------- Wi-Fi while the hotspot is open
// While the router can't be joined, the search for it makes the hotspot change channel and drop its guests. So the
// search pauses while someone is on the hotspot, and starts again when they leave or save a network.
static bool staTrying = false;
static uint32_t staSince = 0;

static void staBegin() {
  staTrying = false;
  if (cfg.wifiSsid.isEmpty()) return;
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  staTrying = true;
  staSince = millis();
}

static void portalWifi() {
  static uint32_t lastLook = 0;
  uint32_t now = millis();
  if (now - lastLook < 1000) return;
  lastLook = now;
  bool joined = WiFi.status() == WL_CONNECTED;
  uint8_t guests = WiFi.softAPgetStationNum();
  if (portalWhy == PORTAL_NO_WIFI && joined && !guests && now - lastHit > BACK_ONLINE_MS) {
    Serial.println(F("setup: Wi-Fi is back and nobody is using the hotspot, restarting into monitoring"));
    restartPlanned(WHY_HOTSPOT);
  }
  if (!joined && staTrying && guests && now - staSince > 15000) {
    WiFi.disconnect();
    staTrying = false;
    Serial.println(F("setup: pausing the search for the router while someone is on the hotspot"));
  }
  if (!staTrying && !guests && !joined) staBegin();
}

// ---------------------------------------------------------------- settings
static void handlePassword() {
  if (!guard(true)) return;
  String fresh = server.arg("new");
  if (cfg.webHash.length() && !webPasswordOk(server.arg("current"))) { fail(400, F("The current password is wrong.")); return; }
  if (fresh.length() < MIN_PASSWORD) { fail(400, F("Use at least 6 characters.")); return; }
  if (fresh.length() > 64) { fail(400, F("Use at most 64 characters.")); return; }
  setWebPassword(fresh);
  if (!settingsSave()) { fail(500, F("Could not write the settings file.")); return; }
  endSessions(current);                           // other browsers sign in again
  ok(F("Password saved."));
}

static void handleScan() {
  if (!guard()) return;
  int n = WiFi.scanNetworks();
  String ssid[20];
  int rssi[20];
  bool open[20];
  uint8_t count = 0;
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (s.isEmpty()) continue;
    int at = -1;
    for (uint8_t k = 0; k < count; k++) if (ssid[k] == s) at = k;
    if (at >= 0) { if (WiFi.RSSI(i) > rssi[at]) rssi[at] = WiFi.RSSI(i); continue; }
    if (count == 20) continue;
    ssid[count] = s;
    rssi[count] = WiFi.RSSI(i);
    open[count] = WiFi.encryptionType(i) == ENC_TYPE_NONE;
    count++;
  }
  WiFi.scanDelete();
  String j = F("{\"ok\":true,\"nets\":[");
  bool used[20] = {false};
  for (uint8_t out = 0; out < count; out++) {     // strongest first
    int best = -1;
    for (uint8_t k = 0; k < count; k++) if (!used[k] && (best < 0 || rssi[k] > rssi[best])) best = k;
    used[best] = true;
    if (out) j += ',';
    j += F("{\"ssid\":");
    j += js(ssid[best]);
    j += F(",\"rssi\":");
    j += rssi[best];
    j += F(",\"open\":");
    j += jb(open[best]);
    j += '}';
  }
  j += F("]}");
  sendJson(200, j);
}

static void handleWifi() {
  if (!guard()) return;
  String ssid = server.arg("ssid");
  ssid.trim();
  String pass = server.arg("pass");
  if (ssid.isEmpty()) { fail(400, F("Type or pick a network name.")); return; }
  if (ssid.length() > 32) { fail(400, F("Network names have at most 32 characters.")); return; }
  if (pass.length() > 64) { fail(400, F("Wi-Fi passwords have at most 64 characters.")); return; }
  if (ssid != cfg.wifiSsid) cfg.wifiPass = pass;          // a new network: the typed password (blank = open network)
  else if (pass.length()) cfg.wifiPass = pass;
  cfg.wifiSsid = ssid;
  if (!settingsSave()) { fail(500, F("Could not write the settings file.")); return; }
  if (hotspot) {
    staBegin();
  } else {
    WiFi.disconnect();
    WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  }
  ok(String(F("Saved. Joining ")) + ssid + "…");
}

static void handleHotspot() {
  if (!guard()) return;
  String name = server.arg("ap_ssid");
  name.trim();
  String pass = server.arg("ap_pass");
  if (name.isEmpty() || name.length() > 32) { fail(400, F("The hotspot name needs 1 to 32 characters.")); return; }
  if (pass.length() && (pass.length() < 8 || pass.length() > 63)) { fail(400, F("The hotspot password needs 8 to 63 characters.")); return; }
  cfg.apSsid = name;
  if (pass.length()) cfg.apPass = pass;
  if (!settingsSave()) { fail(500, F("Could not write the settings file.")); return; }
  ok(hotspot ? F("Saved. The hotspot uses it from its next opening.") : F("Saved."));
}

static void handleDevices() {
  if (!guard()) return;
  int n = constrain(server.arg("n").toInt(), 0, MAX_DEVICES);
  Device devs[MAX_DEVICES];
  uint8_t count = 0;
  for (int i = 0; i < n; i++) {
    String p = String(F("d")) + String(i) + "_";
    String url = server.arg(p + "url");
    url.trim();
    if (url.isEmpty()) continue;
    if (!url.startsWith("http://") && !url.startsWith("https://")) {
      fail(400, String(F("Device ")) + String(i + 1) + ": the URL must start with http:// or https://");
      return;
    }
    Device& d = devs[count++];
    d.url = url;
    d.name = server.arg(p + "name");
    d.name.replace("|", "");
    d.name.trim();
    d.name = d.name.substring(0, 24);
    if (d.name.isEmpty()) d.name = String(F("Device ")) + String(count);
    d.enabled = server.arg(p + "on") == "1";
    d.kind = constrain(server.arg(p + "kind").toInt(), 0, CK_COUNT - 1);
    d.slowMs = d.kind == CK_WEB ? constrain(server.arg(p + "slow").toInt(), 0, 60000) : 0;
  }
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    cfg.dev[i] = devs[i];
    lastStatus[i] = ST_UNKNOWN;
    lastDetail[i] = "";
  }
  silenceEnd();                                   // the list changed: what was silenced may not be there any more
  if (!settingsSave()) { fail(500, F("Could not write the settings file.")); return; }
  if (!hotspot) requestCheck();
  ok(F("Devices saved."));
}

static void handleDisplay() {
  if (!guard()) return;
  cfg.brightness = constrain(server.arg("bright").toInt(), 0, 15);
  cfg.rotation = rotationDegrees(server.arg("rotation").toInt());
  cfg.checkEverySec = constrain(server.arg("every").toInt(), 5, 3600);
  if (server.hasArg("retries")) cfg.retries = constrain(server.arg("retries").toInt(), 0, 5);
  if (server.hasArg("checkled")) cfg.checkLed = constrain(server.arg("checkled").toInt(), 0, 1 + BLINK_TYPES);
  displaySetBrightness(cfg.brightness);
  displaySetRotation(cfg.rotation);
  if (!settingsSave()) { fail(500, F("Could not write the settings file.")); return; }
  ok(F("Display saved."));
}

// One status image from the page's fields s<prefix>_blink, _type, _on and _off.
static bool indFromArgs(const String& prefix, Indication& in) {
  in.blink = server.arg(prefix + "blink") == "1";
  in.type = constrain(server.arg(prefix + "type").toInt(), 0, BLINK_TYPES - 1);
  return frameFromHex(server.arg(prefix + "on"), in.on) && frameFromHex(server.arg(prefix + "off"), in.off);
}

static bool blinkFromArgs(const String& prefix, BlinkType& bt) {
  long on = server.arg(prefix + "on").toInt(), off = server.arg(prefix + "off").toInt();
  if (on < 100 || on > 10000 || off < 100 || off > 10000) return false;
  bt.onMs = on;
  bt.offMs = off;
  return true;
}

static void handleIndications() {
  if (!guard()) return;
  BlinkType bt[BLINK_TYPES];
  for (uint8_t i = 0; i < BLINK_TYPES; i++)
    if (!blinkFromArgs(String(F("b")) + String(i), bt[i])) { fail(400, String(F("Blink type ")) + String(i + 1) + ": 0.1 to 10 s on and off."); return; }
  Indication in[IND_COUNT];
  for (uint8_t k = 0; k < IND_COUNT; k++)
    if (!indFromArgs(String(F("s")) + String(k) + "_", in[k])) { fail(400, F("An image could not be read.")); return; }
  memcpy(cfg.blinks, bt, sizeof(bt));
  for (uint8_t k = 0; k < IND_COUNT; k++) cfg.ind[k] = in[k];
  if (!settingsSave()) { fail(500, F("Could not write the settings file.")); return; }
  ok(F("Status images saved."));
}

// Shows one image (as edited, not yet saved) on the display for 8 s.
static void handleIndPreview() {
  if (!guard()) return;
  Indication in;
  BlinkType bt;
  if (!indFromArgs("", in)) { fail(400, F("The image could not be read.")); return; }
  if (in.blink && !blinkFromArgs("b", bt)) { fail(400, F("Blink: 0.1 to 10 s on and off.")); return; }
  if (!in.blink) bt = BlinkType{0, 0};
  previewIndication(in, bt);
  ok(F("On the display for 8 seconds."));
}

static void handleUpdates() {
  if (!guard()) return;
  cfg.autoUpdate = server.arg("auto") == "1";
  cfg.updateHour = constrain(server.arg("hour").toInt(), 0, 23);
  String tz = server.arg("tz");
  for (uint8_t i = 0; i < TZ_COUNT; i++) if (tz == TZ_OPTIONS[i].posix) cfg.tz = tz;
  timeSetup();
  if (!settingsSave()) { fail(500, F("Could not write the settings file.")); return; }
  ok(F("Update settings saved."));
}

static void handleTaps() {
  if (!guard()) return;
  cfg.tapOn = server.arg("on") == "1";
  cfg.tapMin = constrain(server.arg("strength").toInt(), 1, 500);
  cfg.quietMin = constrain(server.arg("min").toInt(), 1, 1440);
  cfg.quietWorse = server.arg("worse") == "1";
  cfg.quietRecover = server.arg("recover") == "1";
  cfg.quietKeep = server.arg("keep") == "1";
  if (!settingsSave()) { fail(500, F("Could not write the settings file.")); return; }
  tapApply();
  silenceSaveSetting();
  ok(F("Tap settings saved."));
}

static void handleSilence() {
  if (!guard()) return;
  if (server.arg("action") == "end") { silenceEnd(); ok(F("Silence ended: every error shows again.")); return; }
  uint8_t n = silenceStart();
  if (!n) { fail(400, F("Nothing is failing right now.")); return; }
  String until = silenceUntilText();
  ok(String(n) + (n == 1 ? " device" : " devices") + " silenced " + (until.length() ? String(F("until ")) + until : String(F("for ")) + String(cfg.quietMin) + " min") + ".");
}

// The last knocks, for the live view on the page (polled about once a second while it's open).
static void handleTapsLive() {
  if (!guard()) return;
  TapBurst b[8];
  uint8_t n = tapRecent(b, 8);
  uint32_t now = millis();
  String j = F("{\"ok\":true,\"on\":");
  j += jb(cfg.tapOn);
  j += F(",\"strength\":");
  j += cfg.tapMin;
  j += F(",\"last\":");
  j += tapLastCount();
  j += F(",\"ago\":");
  j += tapLastAgoSec();
  j += F(",\"cal\":");
  j += jb(tapCalibrating());
  j += F(",\"knocks\":[");
  for (uint8_t i = 0; i < n; i++) {
    if (i) j += ',';
    j += F("{\"e\":");
    j += b[i].edges;
    j += F(",\"ms\":");
    j += b[i].ms;
    j += F(",\"v\":");
    j += b[i].verdict;
    j += F(",\"ago\":");
    j += (now - b[i].at) / 1000;
    j += F(",\"n\":");
    j += b[i].seq;
    j += '}';
  }
  j += F("]}");
  sendJson(200, j);
}

static void handleTapCalibrate() {
  if (!guard()) return;
  tapCalibrate(server.arg("on") == "1");
  ok();
}

static void handleShowErrors() {
  if (!guard()) return;
  showErrors();
  ok();
}

static void handleWiring() {
  if (!guard()) return;
  long w = server.arg("wiring").toInt();
  if (w != WIRING_SOLDERED && w != WIRING_WIRED) { fail(400, F("Unknown wiring.")); return; }
  cfg.wiring = w;
  if (!settingsSave()) { fail(500, F("Could not write the settings file.")); return; }
  pendingRestart = true;
  pendingWhy = WHY_SETTING;
  pendingAt = millis();
  ok(F("Saved. Restarting to use it…"));
}

// ---------------------------------------------------------------- actions
static void handleCheck() {
  if (!guard()) return;
  runCheck();
  ok(F("Checked."));
}

static void handleDisplayTest() {
  if (!guard()) return;
  pendingTest = true;
  pendingAt = millis();
  ok(F("Watch the display: all LEDs for 3 s, then each row, each column, and all LEDs again."));
}

static void handleShowIp() {
  if (!guard()) return;
  showIp();
  ok();
}

static void handleUpdateNow() {
  if (!guard()) return;
  if (WiFi.status() != WL_CONNECTED) { fail(400, F("Not connected to Wi-Fi.")); return; }
  pendingUpdate = true;
  pendingAt = millis();
  ok(F("Checking GitHub. If a newer release exists it's installed and the board restarts."));
}

// Every release on GitHub, newest version first, so one can be picked: newer, or older to go back.
// The failure log and each device's uptime (history.cpp), sent in pieces: the log alone can be a few KB.
static void handleHistory() {
  if (!guard()) return;
  server.sendHeader(F("Cache-Control"), F("no-store"));
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, F("application/json"), String());
  historyJson([](const String& part) { server.sendContent(part); });
  server.sendContent(String());
}

static void handleReleases() {
  if (!guard()) return;
  Release r[12];
  String err;
  uint8_t n = updateReleases(r, 12, err);
  if (!n) { fail(502, String(F("Could not list the releases: ")) + err); return; }
  String j = F("{\"ok\":true,\"current\":\"" FW_VERSION "\",\"releases\":[");
  for (uint8_t i = 0; i < n; i++) {
    if (i) j += ',';
    j += F("{\"tag\":");
    j += js(r[i].tag);
    j += F(",\"date\":");
    j += js(r[i].date);
    j += F(",\"bin\":");
    j += jb(r[i].bin);
    j += F(",\"pre\":");
    j += jb(r[i].pre);
    j += F(",\"cmp\":");
    j += compareVersions(r[i].tag, FW_VERSION);
    j += '}';
  }
  j += F("]}");
  sendJson(200, j);
}

static void handleInstall() {
  if (!guard()) return;
  if (WiFi.status() != WL_CONNECTED) { fail(400, F("Not connected to Wi-Fi.")); return; }
  String tag = server.arg("tag");
  tag.trim();
  if (!tag.startsWith("v") || tag.length() > 16) { fail(400, F("Pick a version.")); return; }
  pendingInstall = tag;
  pendingAt = millis();
  ok(String(compareVersions(tag, FW_VERSION) == 0 ? F("Reinstalling ") : F("Installing ")) + tag + ". The board restarts when it's done.");
}

static void handleRestart() {
  if (!guard()) return;
  pendingRestart = true;
  pendingWhy = WHY_PAGE;
  pendingAt = millis();
  ok(F("Restarting…"));
}

static void handleFactory() {
  if (!guard()) return;
  if (server.arg("confirm") != "ERASE") { fail(400, F("Type ERASE to confirm.")); return; }
  pendingFactory = true;
  pendingAt = millis();
  ok(F("Erasing every setting…"));
}

// A firmware file sent from the page. The session is checked when the upload starts: headers come before the file.
static bool uploadAllowed = false;
static String uploadError;

static String updaterError() {
  String e = Update.getErrorString();
  return e.length() ? e : String(F("unknown error"));
}

static void firmwareUpload() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    uploadError = "";
    uploadAllowed = fromThisPage() && findSession() >= 0 && cfg.webHash.length();
    if (!uploadAllowed) return;
    lastHit = millis();
    Serial.printf_P(PSTR("firmware: receiving %s\n"), up.filename.c_str());
    displayShow(ARROW_DOWN);
    WiFiUDP::stopAll();
    uint32_t space = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
    if (!Update.begin(space, U_FLASH)) uploadError = String(F("Could not start: ")) + updaterError();
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (uploadAllowed && uploadError.isEmpty() && Update.write(up.buf, up.currentSize) != up.currentSize)
      uploadError = String(F("Write failed: ")) + updaterError();
  } else if (up.status == UPLOAD_FILE_END) {
    if (uploadAllowed && uploadError.isEmpty() && !Update.end(true)) uploadError = String(F("Not installed: ")) + updaterError();
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (uploadAllowed) Update.end();
    uploadError = F("The upload was cut off.");
  }
  delay(0);
}

static void firmwareDone() {
  if (!uploadAllowed) { fail(401, F("Please sign in"), "login"); return; }
  if (uploadError.length()) { fail(400, uploadError); return; }
  Serial.println(F("firmware: installed, restarting"));
  pendingRestart = true;
  pendingWhy = WHY_UPLOAD;
  pendingAt = millis();
  ok(F("Installed. Restarting…"));
}

static void handleNotFound() {
  if (hotspot) {                                          // captive portal: everything leads to the page
    server.sendHeader(F("Location"), F("http://192.168.4.1/"), true);
    server.send(302, F("text/plain"), "");
    return;
  }
  fail(404, F("Not found"));
}

// ---------------------------------------------------------------- serving
void webBegin(bool setupHotspot) {
  hotspot = setupHotspot;
  if (!serverStarted) {
    sessionsLoad();
    server.collectHeaders("Cookie", "X-HM");
    server.on("/", HTTP_GET, handlePage);
    server.on("/api/info", HTTP_GET, handleInfo);
    server.on("/api/login", HTTP_POST, handleLogin);
    server.on("/api/logout", HTTP_POST, handleLogout);
    server.on("/api/state", HTTP_GET, handleState);
    server.on("/api/password", HTTP_POST, handlePassword);
    server.on("/api/scan", HTTP_GET, handleScan);
    server.on("/api/wifi", HTTP_POST, handleWifi);
    server.on("/api/hotspot", HTTP_POST, handleHotspot);
    server.on("/api/devices", HTTP_POST, handleDevices);
    server.on("/api/display", HTTP_POST, handleDisplay);
    server.on("/api/indications", HTTP_POST, handleIndications);
    server.on("/api/ind-preview", HTTP_POST, handleIndPreview);
    server.on("/api/updates", HTTP_POST, handleUpdates);
    server.on("/api/wiring", HTTP_POST, handleWiring);
    server.on("/api/taps", HTTP_POST, handleTaps);
    server.on("/api/silence", HTTP_POST, handleSilence);
    server.on("/api/show-errors", HTTP_POST, handleShowErrors);
    server.on("/api/taps-live", HTTP_GET, handleTapsLive);
    server.on("/api/tap-calibrate", HTTP_POST, handleTapCalibrate);
    server.on("/api/check", HTTP_POST, handleCheck);
    server.on("/api/show-ip", HTTP_POST, handleShowIp);
    server.on("/api/display-test", HTTP_POST, handleDisplayTest);
    server.on("/api/update-now", HTTP_POST, handleUpdateNow);
    server.on("/api/releases", HTTP_GET, handleReleases);
    server.on("/api/history", HTTP_GET, handleHistory);
    server.on("/api/install", HTTP_POST, handleInstall);
    server.on("/api/restart", HTTP_POST, handleRestart);
    server.on("/api/factory", HTTP_POST, handleFactory);
    server.on("/api/firmware", HTTP_POST, firmwareDone, firmwareUpload);
    server.onNotFound(handleNotFound);
    server.begin();
    serverStarted = true;
  }
  if (hotspot) dns.start(53, "*", IPAddress(192, 168, 4, 1));
  lastHit = millis();
}

// Serve waiting requests and run what they asked for. Call often.
void webPoll() {
  static bool busy = false;
  if (busy) return;                                         // a page handler is running a check that called back here
  busy = true;
  if (hotspot) dns.processNextRequest();
  server.handleClient();
  uint32_t now = millis();
  if (pendingUpdate && now - pendingAt > 500) {
    pendingUpdate = false;
    Serial.println(updateNow());                            // restarts the board when it installs
  }
  if (pendingInstall.length() && now - pendingAt > 500) {
    String tag = pendingInstall;
    pendingInstall = "";
    Serial.println(updateTo(tag));                          // restarts the board when it installs
  }
  if (pendingTest && now - pendingAt > 300) {
    pendingTest = false;
    displayTest();
  }
  if (pendingRestart && now - pendingAt > 1000) restartPlanned(pendingWhy);
  if (pendingFactory && now - pendingAt > 1000) factoryReset();
  busy = false;
}

void portalRun(PortalReason why) {
  portalWhy = why;
  Serial.println(why == PORTAL_NO_WIFI ? F("setup: no Wi-Fi, opening the setup hotspot") : F("setup: opening the setup hotspot"));
  consoleInPortal = true;

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.setPhyMode(WIFI_PHY_MODE_11G);                       // as in monitoring (HealthMon.ino): no 802.11n driver crash
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  WiFi.softAP(cfg.apSsid.c_str(), cfg.apPass.length() >= 8 ? cfg.apPass.c_str() : nullptr);
  WiFi.setOutputPower(8.5);                                 // the hotspot is for a phone nearby: less radio, fewer display upsets
  staBegin();
  timeSetup();
  if (why == PORTAL_NO_WIFI) logEvent(LOG_ERROR, F("No Wi-Fi: the setup hotspot opened, monitoring paused"));   // (lost, or not set)
  else logEvent(LOG_INFO, F("Setup hotspot opened"));

  webBegin(true);
  Serial.printf_P(PSTR("setup: hotspot \"%s\", open http://192.168.4.1\n"), cfg.apSsid.c_str());
  consoleBegin();
  showIp();                                                 // 192.168.4.1 rolls by once, then the Wi-Fi symbol

  while (true) {
    webPoll();
    consolePoll();
    buttonPoll();
    portalWifi();
    historyPoll();                                          // log entries waiting for the internet time
    if (!displayScrolling()) {
      // Opened because the saved network can't be reached: the crossed Wi-Fi symbol blinks until it can be joined
      // again. Opened on purpose (or nothing saved yet): the Wi-Fi symbol, steady.
      static const uint8_t BLANK[8] = {0};
      if (why == PORTAL_NO_WIFI && cfg.wifiSsid.length() && WiFi.status() != WL_CONNECTED) {
        displayCheckLed(0, 0, 0);
        displayBlink(WIFI_CROSSED, BLANK, 600, 400);
      } else {
        displayShow(WIFI_ICON);
      }
    }
    if (cfg.wifiSsid.length() && millis() - lastHit > IDLE_RESTART_MS) {
      Serial.println(F("setup: idle, restarting into monitoring"));
      restartPlanned(WHY_HOTSPOT);
    }
    delay(2);
  }
}
