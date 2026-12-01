// Firmware updates from the GitHub releases of UPDATE_REPO.
//
// The latest release is found from the redirect of github.com/<repo>/releases/latest (…/tag/vX.Y.Z), so no API
// call or JSON is needed. When it is newer than FW_VERSION, its HealthMon.bin is flashed and the board restarts.
// Settings in LittleFS are kept.
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266httpUpdate.h>
#include <WiFiClientSecureBearSSL.h>
#include <time.h>
#include "app.h"

static String lastResult = "No check yet";

String updateLastResult() { return lastResult; }

void timeSetup() {
  configTime(cfg.tz.c_str(), "pool.ntp.org", "time.nist.gov");
}

static bool timeKnown(struct tm& t) {
  time_t now = time(nullptr);
  if (now < 1700000000) return false;            // NTP not answered yet
  localtime_r(&now, &t);
  return true;
}

String localTimeText() {
  struct tm t;
  if (!timeKnown(t)) return "unknown (no internet time yet)";
  char b[32];
  strftime(b, sizeof(b), "%Y-%m-%d %H:%M", &t);
  return b;
}

// "1.2.10" -> comparable parts; anything missing counts as 0.
static int compareVersions(const String& a, const String& b) {
  int ia = 0, ib = 0;
  for (int part = 0; part < 3; part++) {
    long va = 0, vb = 0;
    while (ia < (int)a.length() && isDigit(a[ia])) va = va * 10 + (a[ia++] - '0');
    while (ib < (int)b.length() && isDigit(b[ib])) vb = vb * 10 + (b[ib++] - '0');
    if (va != vb) return va < vb ? -1 : 1;
    if (ia < (int)a.length()) ia++;
    if (ib < (int)b.length()) ib++;
  }
  return 0;
}

static bool latestTag(String& tag, String& err) {
  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(10000);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.setUserAgent("skopgo-monhealth/" FW_VERSION);
  if (!http.begin(client, "https://github.com/" UPDATE_REPO "/releases/latest")) {
    err = "could not start the request";
    return false;
  }
  const char* keys[] = {"Location"};
  http.collectHeaders(keys, 1);
  int code = http.GET();
  String location = http.header("Location");
  http.end();
  if (code <= 0) {
    err = "GitHub did not answer (" + HTTPClient::errorToString(code) + ")";
    return false;
  }
  int at = location.lastIndexOf("/tag/");
  if ((code != 301 && code != 302) || at < 0) {
    err = "no release found (HTTP " + String(code) + ")";
    return false;
  }
  tag = location.substring(at + 5);
  return true;
}

String updateNow() {
  if (WiFi.status() != WL_CONNECTED) return lastResult = "Not connected to Wi-Fi";
  String tag, err;
  if (!latestTag(tag, err)) return lastResult = "Update check failed: " + err;
  String latest = tag.startsWith("v") ? tag.substring(1) : tag;
  if (compareVersions(latest, FW_VERSION) <= 0) {
    return lastResult = "Up to date (" FW_VERSION ", latest " + tag + ") at " + localTimeText();
  }

  Serial.printf("update: installing %s over %s\n", tag.c_str(), FW_VERSION);
  displayShow(ARROW_DOWN);
  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  ESPhttpUpdate.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  ESPhttpUpdate.rebootOnUpdate(true);
  String url = "https://github.com/" UPDATE_REPO "/releases/download/" + tag + "/" UPDATE_ASSET;
  t_httpUpdate_return r = ESPhttpUpdate.update(client, url, FW_VERSION);
  // On success the board restarts inside update() and never gets here.
  if (r == HTTP_UPDATE_NO_UPDATES) return lastResult = "No update offered for " + tag;
  return lastResult = "Update to " + tag + " failed: " + ESPhttpUpdate.getLastErrorString();
}

void updateLoop() {
  static uint32_t lastLook = 0;
  static int doneDay = -1;
  if (millis() - lastLook < 30000) return;
  lastLook = millis();
  if (!cfg.autoUpdate) return;
  struct tm t;
  if (!timeKnown(t)) return;
  if (t.tm_hour == cfg.updateHour && t.tm_yday != doneDay) {
    doneDay = t.tm_yday;                          // once a day, at the chosen hour
    String r = updateNow();
    if (consoleLog) Serial.printf("\n[update] %s\n", r.c_str());
  }
}
