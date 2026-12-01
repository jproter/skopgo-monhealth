// The settings and status page, served in two ways:
//
//  - Setup hotspot (portalRun): started when Flash is pressed in the first seconds after power-up, or when no Wi-Fi
//    is saved. The NodeMCU opens its own hotspot (cfg.apSsid) and serves the page at http://192.168.4.1 (any address
//    typed while joined redirects there). It also joins the saved router, so devices and updates can be tested.
//  - While monitoring (webBegin(false) + webPoll): the same page at the board's own IP on the router. There it asks
//    for a login: user "admin", password = the setup hotspot password.
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPUpdateServer.h>
#include <DNSServer.h>
#include "app.h"

static ESP8266WebServer server(80);
static ESP8266HTTPUpdateServer fileUpdater;
static DNSServer dns;
static uint32_t lastHit = 0;
static bool hotspot = false;            // serving the setup hotspot (true) or the router network (false)
static const char* WEB_USER = "admin";
static bool pendingUpdate = false, pendingRestart = false;
static uint32_t pendingAt = 0;
static String notice;
static String scanOptions;
bool consoleInPortal = false;

static const uint32_t IDLE_RESTART_MS = 10UL * 60UL * 1000UL;   // no page opened for 10 min: back to monitoring

static String esc(const String& s) {
  String o;
  o.reserve(s.length() + 8);
  for (char c : s) {
    switch (c) {
      case '&': o += F("&amp;"); break;
      case '<': o += F("&lt;"); break;
      case '>': o += F("&gt;"); break;
      case '"': o += F("&quot;"); break;
      case '\'': o += F("&#39;"); break;
      default: o += c;
    }
  }
  return o;
}

static void scanNetworks() {
  int n = WiFi.scanNetworks();
  scanOptions = "";
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i).isEmpty() || scanOptions.indexOf("\"" + esc(WiFi.SSID(i)) + "\"") >= 0) continue;
    scanOptions += "<option value=\"" + esc(WiFi.SSID(i)) + "\">" + String(WiFi.RSSI(i)) + " dBm</option>";
  }
  WiFi.scanDelete();
}

static const char PAGE_HEAD[] PROGMEM = R"(<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>HealthMon setup</title><style>
body{font-family:-apple-system,system-ui,sans-serif;max-width:860px;margin:0 auto;padding:16px;color:#222}
h1{font-size:20px;font-weight:600}h2{font-size:16px;margin:24px 0 8px;border-bottom:1px solid #ddd;padding-bottom:4px}
label{display:block;font-size:13px;color:#555;margin:10px 0 3px}input,select{font-size:15px;padding:6px;width:100%;box-sizing:border-box}
input[type=checkbox]{width:auto}table{width:100%;border-collapse:collapse}td{padding:3px 2px;vertical-align:middle}
button{font-size:15px;padding:8px 14px;margin:6px 6px 0 0}.note{font-size:13px;color:#666}
.msg{background:#eef6ee;border:1px solid #9c9;padding:8px;margin:8px 0}.st td{border-bottom:1px solid #eee;font-size:14px}
</style></head><body>)";

static void sendPage(const String& body) {
  String html = FPSTR(PAGE_HEAD);
  html += body;
  html += F("</body></html>");
  server.send(200, "text/html; charset=utf-8", html);
}

static String staText() {
  if (cfg.wifiSsid.isEmpty()) return "no network saved";
  if (WiFi.status() == WL_CONNECTED) return "connected to " + esc(cfg.wifiSsid) + " (" + WiFi.localIP().toString() + ")";
  return "not connected to " + esc(cfg.wifiSsid);
}

// On the router network the page needs the login; on the setup hotspot, joining it was the login.
static bool allowed() {
  if (hotspot || server.authenticate(WEB_USER, cfg.apPass.c_str())) return true;
  server.requestAuthentication(BASIC_AUTH, "HealthMon");
  return false;
}

static const char* statusColor(Status s) {
  switch (s) {
    case ST_OK:    return "#1a7f37";
    case ST_ALARM: return "#b26a00";
    case ST_DOWN:  return "#c62828";
    default:       return "#666";
  }
}

static String ago(uint32_t ms) {
  uint32_t s = ms / 1000;
  if (s < 120) return String(s) + " s ago";
  if (s < 7200) return String(s / 60) + " min ago";
  return String(s / 3600) + " h ago";
}

static String statusSection() {
  String b = F("<h2>Status</h2>");
  if (hotspot) {
    b += F("<p class=note>The setup hotspot is open, so nothing is being monitored now. Use <b>Check devices now</b> below.</p>");
    return b;
  }
  b += "<p>Overall: <b style=\"color:" + String(statusColor(overallStatus)) + "\">" + (overallStatus == ST_UNKNOWN ? "no result yet" : statusName(overallStatus)) + "</b>";
  if (lastCheckAt) b += " &middot; <span class=note>checked " + ago(millis() - lastCheckAt) + "</span>";
  b += F(" &middot; <a href=\"/\">Refresh</a></p><table class=st>");
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (d.url.isEmpty()) continue;
    n++;
    Status s = d.enabled ? lastStatus[i] : ST_UNKNOWN;
    b += "<tr><td><b>" + esc(d.name) + "</b></td><td style=\"color:" + statusColor(s) + "\">" + (d.enabled ? statusName(s) : "off") +
         "</td><td class=note>" + esc(d.enabled ? lastDetail[i] : String("not monitored")) + "</td></tr>";
  }
  if (!n) b += F("<tr><td>No devices saved.</td></tr>");
  b += F("</table>");
  return b;
}

static void handleRoot() {
  if (!allowed()) return;
  lastHit = millis();
  if (server.hasArg("scan")) scanNetworks();
  String b;
  b.reserve(7000);
  b += F("<h1>SkopGO HealthMon</h1>");
  if (notice.length()) { b += "<div class=msg>" + esc(notice) + "</div>"; notice = ""; }
  b += "<p class=note>Firmware " FW_VERSION " &middot; Wi-Fi: " + staText() + "</p>";
  b += statusSection();

  b += F("<form method=post action=/save>");

  b += F("<h2>Wi-Fi</h2><label>Network name</label><input name=ssid list=nets autocomplete=off value=\"");
  b += esc(cfg.wifiSsid) + F("\"><datalist id=nets>") + scanOptions + F("</datalist>");
  b += F("<p class=note><a href=\"/?scan=1\">Scan for networks again</a></p>");
  b += F("<label>Password</label><input name=pass type=password autocomplete=off placeholder=\"Leave blank to keep the saved one\">");

  b += F("<h2>Setup hotspot</h2><p class=note>The network this setup runs on. Changes apply at the next setup.</p>");
  b += F("<label>Hotspot name</label><input name=ap_ssid maxlength=32 value=\"") + esc(cfg.apSsid) + F("\">");
  b += F("<label>Hotspot password (8 or more characters)</label><input name=ap_pass type=password minlength=8 placeholder=\"Leave blank to keep the saved one\">");

  b += F("<h2>Monitored devices</h2><p class=note>Ticked devices are checked. An empty URL removes the row. "
         "Check: <b>OK/ALARM text</b> for JOTA2; <b>web page</b> for sites (HTTP &lt; 400 is fine; above the slow limit in ms is an alarm, 0 = none); "
         "<b>JSON status</b> for answers like {\"status\":\"ok\"}.</p><table>");
  b += F("<tr><td class=note>On</td><td class=note>Name</td><td class=note>URL</td><td class=note>Check</td><td class=note>Slow ms</td></tr>");
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    String n(i);
    b += "<tr><td><input type=checkbox name=d" + n + "_on" + (d.enabled ? " checked" : "") + "></td>";
    b += "<td style=\"width:30%\"><input name=d" + n + "_name maxlength=24 value=\"" + esc(d.name) + "\"></td>";
    b += "<td><input name=d" + n + "_url placeholder=\"http://10.2.1.5:8000/api/monitor\" value=\"" + esc(d.url) + "\"></td>";
    b += "<td><select name=d" + n + "_kind>";
    for (uint8_t k = 0; k < CK_COUNT; k++)
      b += "<option value=" + String(k) + (d.kind == k ? " selected" : "") + ">" + checkKindName(k) + "</option>";
    b += "</select></td><td style=\"width:70px\"><input name=d" + n + "_slow type=number min=0 max=60000 value=\"" + String(d.slowMs) + "\"></td></tr>";
  }
  b += F("</table>");

  b += F("<h2>Display</h2><label>Brightness (0 to 15)</label><input name=bright type=number min=0 max=15 value=\"");
  b += String(cfg.brightness) + F("\"><label>Image rotation</label><select name=rotation>");
  {
    static const int16_t ROT[] = {0, 90, 180, -90};
    static const char* const ROT_LABEL[] = {"0\xC2\xB0 (as built)", "90\xC2\xB0 clockwise", "180\xC2\xB0", "-90\xC2\xB0 (counter-clockwise)"};
    for (uint8_t i = 0; i < 4; i++)
      b += "<option value=" + String(ROT[i]) + (cfg.rotation == ROT[i] ? " selected" : "") + ">" + ROT_LABEL[i] + "</option>";
  }
  b += F("</select><label>Check every (seconds)</label><input name=every type=number min=5 max=3600 value=\"");
  b += String(cfg.checkEverySec) + F("\">");

  b += F("<h2>Updates</h2><label><input type=checkbox name=auto_update");
  b += cfg.autoUpdate ? F(" checked") : F("");
  b += F("> Update automatically once a day</label><label>At (hour)</label><select name=hour>");
  for (uint8_t h = 0; h < 24; h++) {
    char lbl[8];
    snprintf(lbl, sizeof(lbl), "%02u:00", h);
    b += "<option value=" + String(h) + (h == cfg.updateHour ? " selected" : "") + ">" + lbl + "</option>";
  }
  b += F("</select><label>Time zone</label><select name=tz>");
  for (uint8_t i = 0; i < TZ_COUNT; i++) {
    b += "<option value=\"" + esc(TZ_OPTIONS[i].posix) + "\"" + (cfg.tz == TZ_OPTIONS[i].posix ? " selected" : "") + ">" + TZ_OPTIONS[i].label + "</option>";
  }
  b += F("</select><p class=note>Last check: ");
  b += esc(updateLastResult()) + F("</p>");

  b += F("<p><button type=submit>Save</button></p></form>");

  b += F("<h2>Actions</h2>");
  b += F("<form method=post action=/test style=\"display:inline\"><button>Check devices now</button></form>");
  b += F("<form method=post action=/update-now style=\"display:inline\"><button>Update now</button></form>");
  b += hotspot ? F("<form method=post action=/restart style=\"display:inline\"><button>Finish and restart</button></form>")
               : F("<form method=post action=/restart style=\"display:inline\"><button>Restart</button></form>");
  b += F("<p class=note>Update now installs the latest release from GitHub when it's newer (needs the Wi-Fi above). ");
  b += F("<a href=\"/firmware\">Upload a firmware file</a> to install a .bin by hand.</p>");
  if (hotspot) b += F("<p class=note>With no page opened for 10 minutes, the device restarts and goes back to monitoring.</p>");
  else b += F("<p class=note>This page asks for user <b>admin</b> and the setup hotspot password.</p>");
  sendPage(b);
}

static void redirectHome() {
  server.sendHeader("Location", "/", true);
  server.send(303, "text/plain", "");
}

static void handleSave() {
  if (!allowed()) return;
  lastHit = millis();
  String err;
  String ssid = server.arg("ssid");
  ssid.trim();
  String pass = server.arg("pass");
  String apSsid = server.arg("ap_ssid");
  apSsid.trim();
  String apPass = server.arg("ap_pass");
  if (apSsid.isEmpty()) err += "The hotspot needs a name. ";
  if (apPass.length() && apPass.length() < 8) err += "The hotspot password needs 8 or more characters. ";

  Device devs[MAX_DEVICES];
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    String n(i);
    String url = server.arg("d" + n + "_url");
    url.trim();
    if (url.isEmpty()) continue;
    if (!url.startsWith("http://") && !url.startsWith("https://")) err += "Device " + String(i + 1) + ": the URL must start with http:// or https://. ";
    devs[i].url = url;
    devs[i].name = server.arg("d" + n + "_name");
    devs[i].name.trim();
    if (devs[i].name.isEmpty()) devs[i].name = "Device " + String(i + 1);
    devs[i].enabled = server.hasArg("d" + n + "_on");
    devs[i].kind = constrain(server.arg("d" + n + "_kind").toInt(), 0, CK_COUNT - 1);
    devs[i].slowMs = constrain(server.arg("d" + n + "_slow").toInt(), 0, 60000);
  }
  if (err.length()) {
    notice = "Not saved. " + err;
    redirectHome();
    return;
  }

  bool wifiChanged = ssid != cfg.wifiSsid || pass.length();
  if (ssid != cfg.wifiSsid) cfg.wifiPass = pass;          // a new network: the typed password (blank = open network)
  else if (pass.length()) cfg.wifiPass = pass;
  cfg.wifiSsid = ssid;
  cfg.apSsid = apSsid;
  if (apPass.length()) cfg.apPass = apPass;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) cfg.dev[i] = devs[i];
  cfg.brightness = constrain(server.arg("bright").toInt(), 0, 15);
  if (server.hasArg("rotation")) cfg.rotation = rotationDegrees(server.arg("rotation").toInt());
  cfg.checkEverySec = constrain(server.arg("every").toInt(), 5, 3600);
  cfg.autoUpdate = server.hasArg("auto_update");
  cfg.updateHour = constrain(server.arg("hour").toInt(), 0, 23);
  if (server.arg("tz").length()) cfg.tz = server.arg("tz");

  notice = settingsSave() ? "Saved." : "Could not write the settings file.";
  if (!hotspot) fileUpdater.updateCredentials(WEB_USER, cfg.apPass);
  displaySetBrightness(cfg.brightness);
  displaySetRotation(cfg.rotation);
  timeSetup();
  if (wifiChanged && cfg.wifiSsid.length()) {
    WiFi.disconnect();
    WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
    notice += " Joining " + cfg.wifiSsid + "…";
  }
  redirectHome();
}

static void handleTest() {
  if (!allowed()) return;
  lastHit = millis();
  String b = F("<h1>Device check</h1><p class=note>Wi-Fi: ");
  b += staText() + F("</p><table class=st>");
  uint8_t n = 0;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (d.url.isEmpty()) continue;
    n++;
    String detail;
    Status s = d.enabled ? checkDevice(d, detail) : ST_UNKNOWN;
    if (!d.enabled) detail = "not monitored";
    b += "<tr><td><b>" + esc(d.name) + "</b><br><span class=note>" + esc(d.url) + "</span></td><td>" + statusName(s) + "</td><td class=note>" + esc(detail) + "</td></tr>";
  }
  if (!n) b += F("<tr><td>No devices saved.</td></tr>");
  b += F("</table><p><a href=\"/\">Back to settings</a></p>");
  sendPage(b);
}

static void handleUpdateNow() {
  if (!allowed()) return;
  lastHit = millis();
  pendingUpdate = true;
  pendingAt = millis();
  sendPage(F("<h1>Checking for an update…</h1><p>If a newer release exists it's installed and the device restarts "
             "into monitoring (the display shows a down arrow meanwhile). Otherwise this page goes back to the settings.</p>"
             "<meta http-equiv=refresh content=\"20;url=/\">"));
}

static void handleRestart() {
  if (!allowed()) return;
  pendingRestart = true;
  pendingAt = millis();
  sendPage(hotspot ? F("<h1>Restarting</h1><p>The device goes back to monitoring. You can leave this hotspot.</p>")
                   : F("<h1>Restarting</h1><p>Back in about 20 seconds.</p><meta http-equiv=refresh content=\"20;url=/\">"));
}

void webBegin(bool setupHotspot) {
  hotspot = setupHotspot;
  server.on("/", HTTP_GET, handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/test", HTTP_POST, handleTest);
  server.on("/update-now", HTTP_POST, handleUpdateNow);
  server.on("/restart", HTTP_POST, handleRestart);
  if (hotspot) {
    fileUpdater.setup(&server, "/firmware");
    dns.start(53, "*", IPAddress(192, 168, 4, 1));
    server.onNotFound([]() {                                // captive portal: everything leads to the settings
      server.sendHeader("Location", "http://192.168.4.1/", true);
      server.send(302, "text/plain", "");
    });
  } else {
    fileUpdater.setup(&server, "/firmware", WEB_USER, cfg.apPass);
    server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  }
  server.begin();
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
    notice = updateNow();                                   // restarts the board when it installs
    Serial.println(notice);
  }
  if (pendingRestart && now - pendingAt > 1000) ESP.restart();
  busy = false;
}

void portalRun() {
  Serial.println("setup: starting the portal");
  consoleInPortal = true;
  displayShow(WIFI_ICON);

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  WiFi.softAP(cfg.apSsid.c_str(), cfg.apPass.length() >= 8 ? cfg.apPass.c_str() : nullptr);
  if (cfg.wifiSsid.length()) WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  scanNetworks();
  timeSetup();

  webBegin(true);
  Serial.printf("setup: hotspot \"%s\", open http://192.168.4.1\n", cfg.apSsid.c_str());
  consoleBegin();

  while (true) {
    webPoll();
    consolePoll();
    buttonPoll();
    if (!displayScrolling()) displayShow(WIFI_ICON);
    uint32_t now = millis();
    if (cfg.wifiSsid.length() && now - lastHit > IDLE_RESTART_MS) {
      Serial.println("setup: idle, restarting into monitoring");
      ESP.restart();
    }
    delay(2);
  }
}
