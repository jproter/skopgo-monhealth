// Firmware updates from the GitHub releases of UPDATE_REPO.
//
// The latest release is found from the redirect of github.com/<repo>/releases/latest (…/tag/vX.Y.Z), so no API
// call or JSON is needed. When it is newer than FW_VERSION, its firmware is flashed and the board restarts.
// Settings in LittleFS are kept.
//
// Memory: an HTTPS connection needs a receive buffer as big as the biggest TLS record the server sends, 16 KB unless
// the server agrees to smaller ones (the "max fragment length" extension). After hours of running, the board's ~28 KB
// of free memory no longer has 17 KB in one piece, and a connection that needs it fails ("Unable to allocate memory
// for SSL structures and buffers"). github.com and api.github.com agree to 4 KB records; GitHub's file host
// (release-assets.githubusercontent.com) does not. So everything here uses 4 KB buffers, and the firmware itself comes
// from api.github.com: the release workflow also puts every release's file on the "firmware" branch as
// HealthMon-vX.Y.Z.bin, which the API hands out directly. Only a release missing there (an older one) is still taken
// from the file host, with the full 16 KB buffer.
//
// "Check now" on the page lists every release instead (GitHub's releases API, read as it streams in: only a few
// keys are picked out, nothing is kept whole), so any one can be installed: a newer one, or an older one to go back.
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266httpUpdate.h>
#include <Updater.h>
#include <time.h>
#include "app.h"
#include "quiettls.h"

static const int SMALL_RECV = 4096, SMALL_SEND = 512;   // TLS buffers for github.com and api.github.com (see above)
#define FIRMWARE_BRANCH "firmware"

static String memoryText() {
  return String(F(" [free memory ")) + ESP.getFreeHeap() + F(", biggest block ") + ESP.getMaxFreeBlockSize() + "]";
}

static String result = "No check yet";
static uint16_t resultSeq = 0;                   // goes up with every new result, so the page sees it change

static String setResult(const String& r) {
  result = r;
  resultSeq++;
  return r;
}

static String failed(const String& r) {           // a failure: the Status page's log keeps it too
  logEvent(LOG_ERROR, r);
  return setResult(r);
}

String updateLastResult() { return result; }
uint16_t updateResultSeq() { return resultSeq; }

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

// "1.2.10" -> comparable parts; anything missing counts as 0. A leading "v" is skipped.
int compareVersions(String a, String b) {
  if (a.startsWith("v")) a.remove(0, 1);
  if (b.startsWith("v")) b.remove(0, 1);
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

// ---------------------------------------------------------------- github.com's redirects
// github.com answers with about 6 KB of headers, one of them (Content-Security-Policy) over 4 KB long. HTTPClient
// reads each header line whole into a String and copies it again, which needs 8 KB and more in one piece while the
// TLS connection already holds most of the memory: after some hours of running that failed, the redirect's address
// was lost, and an update stopped at GitHub's 302 ("Wrong HTTP Code"). So github.com's answers are read here a byte at
// a time, and only the status code and the Location header are kept.
static int nextByte(WiFiClient& c, uint32_t deadline) {
  while (!c.available()) {
    if (!c.connected() || (int32_t)(millis() - deadline) > 0) return -1;
    delay(1);
  }
  return c.read();
}

// GET https://github.com<path> without following it. Returns the HTTP code (0: no answer, err says why);
// location: where it points to (up to 2000 characters).
static int githubRedirect(const String& path, String& location, String& err) {
  location = "";
  location.reserve(1100);                        // taken now, before the connection: a signed file address is ~900
  QuietTls client;
  client.setBufferSizes(SMALL_RECV, SMALL_SEND);
  client.setTimeout(10000);
  if (!client.connect("github.com", 443)) {
    char e[64] = "";
    int n = client.getLastSSLError(e, sizeof(e));
    err = String(F("could not connect to GitHub")) + (n ? String(F(" (")) + e + ")" : String()) + memoryText();
    return 0;
  }
  client.print(String(F("GET ")) + path + F(" HTTP/1.1\r\nHost: github.com\r\nUser-Agent: skopgo-monhealth/" FW_VERSION
                                             "\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n"));
  uint32_t deadline = millis() + 15000;
  int code = 0;
  // Status line: "HTTP/1.1 302 Found"
  char line[40];
  uint8_t n = 0;
  int ch;
  while ((ch = nextByte(client, deadline)) >= 0 && ch != '\n') if (n < sizeof(line) - 1) line[n++] = ch;
  line[n] = 0;
  if (ch < 0 || strncmp(line, "HTTP/1.", 7) || n < 12) {
    err = F("GitHub did not answer");
    client.stop();
    return 0;
  }
  code = atoi(line + 9);
  // Headers: the name up to ':' (the start of it is enough to tell Location), then the value or nothing of it.
  while (true) {
    char name[12];
    uint8_t k = 0;
    bool colon = false;
    while ((ch = nextByte(client, deadline)) >= 0 && ch != '\n') {
      if (ch == ':') { colon = true; break; }
      if (k < sizeof(name) - 1 && ch != '\r') name[k++] = ch;
    }
    if (ch < 0) break;
    name[k] = 0;
    if (!colon) {
      if (k == 0) break;                         // the empty line: the headers are over
      continue;
    }
    bool isLocation = !strcasecmp(name, "location");
    while ((ch = nextByte(client, deadline)) >= 0 && ch != '\n') {
      if (isLocation && ch != '\r' && location.length() < 2000) location += (char)ch;
    }
    if (ch < 0) break;
  }
  client.stop();
  location.trim();
  return code;
}

static bool latestTag(String& tag, String& err) {
  String location;
  int code = githubRedirect(F("/" UPDATE_REPO "/releases/latest"), location, err);
  if (code <= 0) return false;
  int at = location.lastIndexOf("/tag/");
  if ((code != 301 && code != 302) || at < 0) {
    err = String(F("no release found (HTTP ")) + String(code) + ")";
    return false;
  }
  tag = location.substring(at + 5);
  return true;
}

// ---------------------------------------------------------------- the list of releases
// Picks "tag_name", "prerelease", "published_at" and "browser_download_url" out of the API's JSON as it arrives.
struct ReleaseScanner {
  Release* out;
  uint8_t max, count = 0;
  char win[28] = {0};                            // the last characters seen (outside a value being read)
  uint8_t key = 0;                               // 0 = none; else which key's value comes next
  bool inValue = false;
  String val;

  static constexpr const char* KEYS[4] = {"\"tag_name\"", "\"prerelease\"", "\"published_at\"", "\"browser_download_url\""};

  void push(char c) {
    memmove(win, win + 1, sizeof(win) - 2);
    win[sizeof(win) - 2] = c;
  }
  bool endsWith(const char* k) {
    size_t n = strlen(k), w = sizeof(win) - 1;
    return n <= w && memcmp(win + w - n, k, n) == 0;
  }
  void done(const String& v) {
    if (key == 1) {                               // a new release starts at its tag
      if (count < max) { out[count] = Release(); out[count].tag = v; count++; }
      else key = 0;
    } else if (count && count <= max) {
      Release& r = out[count - 1];
      if (key == 2) r.pre = v.startsWith("t");
      else if (key == 3) r.date = v.substring(0, 10);
      else if (key == 4 && v.endsWith("/" UPDATE_ASSET)) r.bin = true;
    }
    key = 0;
  }
  void feed(char c) {
    if (inValue) {
      if (c == '"') { inValue = false; done(val); val = ""; }
      else if (val.length() < 200) val += c;
      return;
    }
    if (key) {                                    // between a key and its value
      if (c == ' ' || c == ':' || c == '\n' || c == '\r' || c == '\t') return;
      if (c == '"') { inValue = true; val = ""; return; }
      done(String(c));                            // true / false / null: the first letter is enough
      return;
    }
    push(c);
    for (uint8_t k = 0; k < 4; k++)
      if (endsWith(KEYS[k])) { key = k + 1; memset(win, 0, sizeof(win)); break; }
  }
};
constexpr const char* ReleaseScanner::KEYS[4];

static uint8_t readReleases(Release out[], uint8_t max, String& err);

uint8_t updateReleases(Release out[], uint8_t max, String& err) {
  uint8_t n = readReleases(out, max, err);
  if (!n) {
    failed(String(F("Update check failed: ")) + err);
  } else {
    String latest = out[0].tag;
    int c = compareVersions(latest, FW_VERSION);
    setResult(String(F("Checked at ")) + localTimeText() + F(": latest release ") + latest +
              (c > 0 ? F(", newer than the installed ") : c == 0 ? F(", the one installed") : F(", older than the installed ")) +
              (c == 0 ? "" : FW_VERSION));
  }
  return n;
}

static uint8_t readReleases(Release out[], uint8_t max, String& err) {
  if (WiFi.status() != WL_CONNECTED) { err = "Not connected to Wi-Fi"; return 0; }
  QuietTls client;
  client.setBufferSizes(SMALL_RECV, SMALL_SEND);
  HTTPClient http;
  http.setTimeout(10000);
  http.useHTTP10(true);                          // no chunked answer: the stream is the JSON itself
  http.setUserAgent("skopgo-monhealth/" FW_VERSION);
  if (!http.begin(client, "https://api.github.com/repos/" UPDATE_REPO "/releases?per_page=" + String(max))) {
    err = "could not start the request";
    return 0;
  }
  http.addHeader("Accept", "application/vnd.github+json");
  int code = http.GET();
  if (code != 200) {
    err = code > 0 ? String(F("GitHub answered HTTP ")) + String(code) : String(F("GitHub did not answer (")) + HTTPClient::errorToString(code) + ")";
    http.end();
    return 0;
  }
  ReleaseScanner sc;
  sc.out = out;
  sc.max = max;
  WiFiClient* st = http.getStreamPtr();
  uint8_t buf[256];
  uint32_t lastData = millis();
  while (millis() - lastData < 8000) {
    int n = st->available();
    if (n <= 0) {
      if (!http.connected()) break;
      delay(2);
      continue;
    }
    n = st->readBytes(buf, n < (int)sizeof(buf) ? n : sizeof(buf));
    for (int i = 0; i < n; i++) sc.feed(buf[i]);
    lastData = millis();
  }
  http.end();
  // The list can lag a few minutes behind a new release; the "latest" link doesn't.
  String latest, e2;
  if (latestTag(latest, e2)) {
    bool listed = false;
    for (uint8_t i = 0; i < sc.count; i++) listed |= out[i].tag == latest;
    if (!listed) {
      uint8_t at = sc.count < max ? sc.count++ : max - 1;   // full: it takes the place of the oldest
      out[at] = Release();
      out[at].tag = latest;
      out[at].bin = true;                        // every release made by the workflow carries the .bin
    }
  }
  // Newest first, by version.
  for (uint8_t i = 1; i < sc.count; i++)
    for (uint8_t j = i; j > 0 && compareVersions(out[j].tag, out[j - 1].tag) > 0; j--) std::swap(out[j], out[j - 1]);
  if (!sc.count) err = "no releases found";
  return sc.count;
}

// ---------------------------------------------------------------- installing
static bool validTag(const String& tag) {
  if (tag.length() < 6 || tag.length() > 16 || tag[0] != 'v') return false;
  uint8_t dots = 0;
  for (size_t i = 1; i < tag.length(); i++) {
    if (tag[i] == '.') { if (tag[i - 1] == '.' || tag[i - 1] == 'v') return false; dots++; }
    else if (!isDigit(tag[i])) return false;
  }
  return dots == 2 && tag[tag.length() - 1] != '.';
}

// The board restarts into the new firmware (the boot loader copies it into place first). The restart is a planned
// one: failures under way stay open in the log (history.cpp).
static void installed(const String& tag) {
  Serial.printf_P(PSTR("update: %s written, restarting\n"), tag.c_str());
  restartPlanned(WHY_UPDATE);
}

// From the "firmware" branch, through api.github.com, with 4 KB TLS buffers. Returns 1 when the firmware was written
// (the caller restarts), 0 on a failure (err says why), -1 when the branch has no file for this release.
// A download that stalls or drops (it happened at 97%: no data for a minute) is picked up where it stopped, with an
// HTTP Range request, up to MAX_RESUMES times; what was written to the flash so far stays.
static const uint8_t  MAX_RESUMES = 5;
static const uint32_t STALL_MS = 20000;          // no data this long: the connection is given up and opened again

static int installFromApi(const String& tag, String& err) {
  String url = String(F("https://api.github.com/repos/" UPDATE_REPO "/contents/HealthMon-")) + tag + F(".bin?ref=" FIRMWARE_BRANCH);
  int size = -1;
  size_t got = 0;
  uint8_t resumes = 0;
  uint8_t buf[512];
  while (true) {
    String why;                                  // why this connection ended early
    {
      QuietTls client;
      client.setBufferSizes(SMALL_RECV, SMALL_SEND);
      client.setTimeout(15000);
      HTTPClient http;
      http.setTimeout(15000);
      http.useHTTP10(true);                      // the length up front and the bytes as they are, not chunked
      http.setUserAgent("skopgo-monhealth/" FW_VERSION);
      if (!http.begin(client, url)) { err = F("could not start the download"); if (size >= 0) Update.end(); return 0; }
      http.addHeader(F("Accept"), F("application/vnd.github.raw"));
      if (got) http.addHeader(F("Range"), String(F("bytes=")) + got + '-');
      int code = http.GET();
      if (size < 0 && code == 404) { http.end(); return -1; }
      if (code == (got ? 206 : 200)) {
        int len = http.getSize();
        if (size < 0) {                          // the first answer: the whole file
          size = len;
          if (size <= 0) { err = F("GitHub did not say how big the file is"); http.end(); return 0; }
          if (!Update.begin(size)) { err = String(F("no room for it (")) + Update.getErrorString() + ")"; http.end(); return 0; }
        } else if (len != (int)(size - got)) {
          err = String(F("GitHub sent the rest of the file with the wrong length (")) + len + ")";
          http.end();
          Update.end();
          return 0;
        }
        WiFiClient* st = http.getStreamPtr();
        uint32_t lastData = millis();
        while (got < (size_t)size) {
          int n = st->available();
          if (n > 0) {
            size_t want = min(min((size_t)n, sizeof(buf)), (size_t)size - got);
            size_t r = st->read(buf, want);
            if (r && Update.write(buf, r) != r) {
              err = String(F("writing it to the flash failed (")) + Update.getErrorString() + ")";
              http.end();
              Update.end();
              return 0;
            }
            got += r;
            lastData = millis();
          } else if (!st->connected()) {
            why = F("the connection closed");
            break;
          } else if (millis() - lastData > STALL_MS) {
            why = F("no data for 20 s");
            break;
          } else {
            delay(1);
          }
        }
      } else if (code > 0) {
        why = String(F("GitHub answered HTTP ")) + code;
        if (code < 500 && code != 429) {          // not a passing trouble: no point asking again
          err = why;
          http.end();
          if (size >= 0) Update.end();
          return 0;
        }
      } else {
        why = String(F("GitHub did not answer (")) + HTTPClient::errorToString(code) + ")";
      }
      http.end();
    }
    if (size >= 0 && got >= (size_t)size) break;
    if (resumes++ >= MAX_RESUMES) {
      err = size < 0 ? why
                     : String(F("the download stopped at ")) + got + F(" of ") + size + F(" bytes, ") + MAX_RESUMES +
                           F(" times (") + why + ")";
      if (size >= 0) Update.end();
      return 0;
    }
    Serial.printf_P(PSTR("update: %s at %u of %d bytes, trying again\n"), why.c_str(), (unsigned)got, size);
    delay(2000);
  }
  if (!Update.end()) { err = String(F("the file was not accepted (")) + Update.getErrorString() + ")"; return 0; }
  if (resumes) logEvent(LOG_INFO, String(F("Update ")) + tag + F(": the download was resumed ") + resumes +
                                  (resumes == 1 ? F(" time") : F(" times")));
  return 1;
}

// An older release (not on the "firmware" branch): GitHub answers its file's address with a redirect to a signed
// address on its file host (about 900 characters). It is looked up here, on a connection of its own, so a failure says
// which step went wrong and how; the download then starts straight at the file host, with the full 16 KB buffer.
static String fileAddress(const String& tag, String& err) {
  String location;
  int code = githubRedirect(String(F("/" UPDATE_REPO "/releases/download/")) + tag + "/" UPDATE_ASSET, location, err);
  if ((code == 301 || code == 302 || code == 307 || code == 308) && location.startsWith("https://")) return location;
  if (code == 404) err = String(F("GitHub has no ")) + UPDATE_ASSET + F(" in ") + tag + F(" (HTTP 404)");
  else if (code >= 300 && code < 400) err = String(F("GitHub's redirect (HTTP ")) + code + F(") came without an address");
  else if (code > 0) err = String(F("GitHub answered HTTP ")) + code;
  return String();                               // (code 0: githubRedirect said why in err)
}

static String installFromReleaseFile(const String& tag) {
  String err;
  String url = fileAddress(tag, err);
  if (url.isEmpty()) return failed(String(F("Installing ")) + tag + F(" failed: ") + err + memoryText());
  QuietTls client;
  ESPhttpUpdate.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  ESPhttpUpdate.rebootOnUpdate(false);           // the restart is ours: a planned one
  t_httpUpdate_return r = ESPhttpUpdate.update(client, url, FW_VERSION);
  if (r == HTTP_UPDATE_OK) installed(tag);
  if (r == HTTP_UPDATE_NO_UPDATES) return setResult(String(F("No update offered for ")) + tag);
  return failed(String(F("Installing ")) + tag + F(" failed at the file host: ") + ESPhttpUpdate.getLastErrorString() +
                   memoryText());
}

String updateTo(const String& tag) {
  if (WiFi.status() != WL_CONNECTED) return setResult("Not connected to Wi-Fi");
  if (!validTag(tag)) return setResult(String(F("Not a release: ")) + tag);
  Serial.printf_P(PSTR("update: installing %s over %s\n"), tag.c_str(), FW_VERSION);
  displayShow(ARROW_DOWN);
  historyFlush();                                // the uptime of the hour under way, before the restart
  // While the new firmware is written to flash and handed to the boot loader, nothing else of ours runs: the display
  // timer and the tap sensor pause (the display keeps its image), and the RST note's timer stops, since it wrote into
  // the RTC memory where the boot loader's instruction waits for the restart.
  rstClockPause(true);
  tlsQuiet(true);
  String err;
  int r = installFromApi(tag, err);
  String out;
  if (r == 1) installed(tag);                    // never returns
  else if (r == 0) out = failed(String(F("Installing ")) + tag + F(" failed: ") + err + memoryText());
  else out = installFromReleaseFile(tag);        // restarts the board when it installs
  tlsQuiet(false);
  rstClockPause(false);
  return out;
}

String updateNow() {
  if (WiFi.status() != WL_CONNECTED) return setResult("Not connected to Wi-Fi");
  String tag, err;
  if (!latestTag(tag, err)) return failed(String(F("Update check failed: ")) + err);
  if (compareVersions(tag, FW_VERSION) <= 0) {
    return setResult("Up to date (" FW_VERSION ", latest " + tag + ") at " + localTimeText());
  }
  return updateTo(tag);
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
    if (consoleLog) Serial.printf_P(PSTR("\n[update] %s\n"), r.c_str());
  }
}
