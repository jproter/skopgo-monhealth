// Asking one monitored device how it is. Each device has a check kind (app.h):
//
//   CK_TEXT  JOTA2 /api/monitor:  200 "OK" -> OK;  "ALARM" or 503 -> ALARM;  404 -> ALARM (endpoint not deployed);
//                                 other answers -> ALARM;  no answer -> DOWN
//   CK_WEB   web page or plain health URL:  HTTP < 400 -> OK (ALARM when slower than slowMs);  HTTP >= 400 -> DOWN;
//                                 no answer -> DOWN.  Redirects are not followed: a 301 counts as < 400.
//   CK_JSON  {"status": ...}:     "ok" (HTTP < 400) -> OK;  "degraded" or HTTP 404 -> ALARM;  anything else -> DOWN
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <memory>
#include <StackThunk.h>
#include "app.h"
#include "quiettls.h"

static const uint16_t TIMEOUT_MS     = 4000;    // text and JSON checks
static const uint16_t WEB_TIMEOUT_MS = 10000;   // web pages
static const int      MAX_BODY       = 4096;    // longest JSON answer read

// ---------------------------------------------------------------- BearSSL's stack, and quiet interrupts (quiettls.h)
// The ESP8266 core runs BearSSL on a stack of its own, fixed at 6200 bytes. An ECDHE-ECDSA handshake (every HTTPS
// device here) comes within a few bytes of that, and any interrupt landing at the deepest point (Wi-Fi, serial)
// overflowed it: "Stack smashing detected", a crash. The core keeps that stack in two global pointers, read at every
// call, so at start-up it is swapped for a bigger one, taken once and kept for good (no hole left in the memory
// after each check either).
static const uint32_t TLS_STACK_BYTES = 7680;
static const uint32_t PAINT = 0xdeadbeef;       // the core's paint: its overflow check looks at the bottom word
static uint32_t tlsStackWords = 0;
static uint8_t quietDepth = 0;
static uint32_t stackPeak = 0;

void tlsStackInit() {
  stack_thunk_add_ref();                         // the core allocates its 6200 bytes; this reference is never given back
  uint32_t words = TLS_STACK_BYTES / 4;
  free(stack_thunk_ptr);                         // swap them for a bigger stack, in the same place if it fits
  uint32_t* big = (uint32_t*)malloc(words * 4);
  if (!big) {                                    // can't happen this early; if it did, keep the core's size
    words = 6200 / 4;
    big = (uint32_t*)malloc(words * 4);
  }
  for (uint32_t i = 0; i < words; i++) big[i] = PAINT;
  stack_thunk_ptr = big;
  stack_thunk_top = big + words - 1;
  tlsStackWords = words;
}

uint32_t tlsStackSize() { return tlsStackWords * 4; }

// The most of it ever used: the words at the bottom still holding the paint were never reached.
static uint32_t tlsStackUsed() {
  if (!tlsStackWords || !stack_thunk_ptr) return 0;
  uint32_t n = 0;
  while (n < tlsStackWords && stack_thunk_ptr[n] == PAINT) n++;
  return (tlsStackWords - n) * 4;
}

void tlsQuiet(bool on) {
  if (on) {
    if (quietDepth++ == 0) {
      Serial.flush();                            // the serial port's interrupt, too, stays away from the handshake
      displayQuiet(true);
      tapQuiet(true);
    }
  } else if (quietDepth && --quietDepth == 0) {
    displayQuiet(false);
    tapQuiet(false);
  }
}

void tlsNoteStack(uint32_t used) {
  if (!used) used = tlsStackUsed();
  if (used > stackPeak) stackPeak = used;
}

uint32_t tlsStackPeak() { return stackPeak; }

// Ends a check's connection with a reset rather than a close. A connection the board closes first stays in TIME_WAIT
// for about 2 minutes, and its bookkeeping is a small block of memory: with 8 checks every 15 s, dozens of them ended
// up scattered between the big HTTPS buffers, until no block was left big enough for the next connection.
static void endHttp(HTTPClient& http) {
  if (WiFiClient* c = http.getStreamPtr()) c->abort();
  http.end();
}

const char* statusName(Status s) {
  switch (s) {
    case ST_OK:    return "OK";
    case ST_ALARM: return "ALARM";
    case ST_DOWN:  return "DOWN";
    default:       return "-";
  }
}

const char* checkKindName(uint8_t k) {
  switch (k) {
    case CK_WEB:  return "web page";
    case CK_JSON: return "JSON status";
    default:      return "OK/ALARM text";
  }
}

// The value after "key": in a flat JSON text, without quotes. Empty when missing.
static String jsonValue(const String& body, const char* key) {
  String k = String("\"") + key + "\"";
  int at = body.indexOf(k);
  while (at >= 0) {
    int i = at + k.length();
    while (i < (int)body.length() && (body[i] == ' ' || body[i] == '\t')) i++;
    if (i < (int)body.length() && body[i] == ':') {
      i++;
      while (i < (int)body.length() && (body[i] == ' ' || body[i] == '\t')) i++;
      if (i < (int)body.length() && body[i] == '"') {
        int end = body.indexOf('"', i + 1);
        return end < 0 ? String() : body.substring(i + 1, end);
      }
      int end = i;
      while (end < (int)body.length() && body[end] != ',' && body[end] != '}' && body[end] != ']') end++;
      String v = body.substring(i, end);
      v.trim();
      if (v.length() && v[0] != '[' && v[0] != '{') return v;   // a number, true/false or null
    }
    at = body.indexOf(k, at + 1);                               // "offline": [...] before "offline": 3, etc.
  }
  return String();
}

static String uptimeText(const String& secs) {
  long s = secs.toInt();
  if (s < 120) return String(s) + " s";
  if (s < 7200) return String(s / 60) + " min";
  if (s < 172800) return String(s / 3600) + " h";
  return String(s / 86400) + " days";
}

Status checkDevice(const Device& d, String& detail) {
  if (WiFi.status() != WL_CONNECTED) {
    detail = "Wi-Fi not connected";
    return ST_DOWN;
  }
  uint16_t timeout = d.kind == CK_WEB ? WEB_TIMEOUT_MS : TIMEOUT_MS;

  std::unique_ptr<WiFiClient> client;
  if (d.url.startsWith("https://")) {
    client.reset(new QuietTls());                // certificate not checked: a status light needs reachability
  } else {
    client.reset(new WiFiClient());
  }
  client->setTimeout(timeout);

  HTTPClient http;
  http.setTimeout(timeout);
  http.setReuse(false);
  http.setUserAgent("skopgo-healthmon/" FW_VERSION);
  if (!http.begin(*client, d.url)) {
    detail = "bad URL";
    return ST_DOWN;
  }
  uint32_t t0 = millis();
  int code = http.GET();
  uint32_t ms = millis() - t0;
  if (code <= 0) {
    detail = HTTPClient::errorToString(code);
    endHttp(http);
    return ST_DOWN;
  }
  String body;
  int size = http.getSize();
  int limit = d.kind == CK_JSON ? MAX_BODY : d.kind == CK_TEXT ? 64 : 0;
  if (limit && size <= limit && (size >= 0 || d.kind == CK_JSON)) body = http.getString();   // -1: chunked
  endHttp(http);
  body.trim();
  String http_ = String("HTTP ") + code;

  switch (d.kind) {
    case CK_WEB:
      detail = http_ + ", " + ms + " ms";
      if (code >= 400) return ST_DOWN;
      if (d.slowMs && ms > d.slowMs) { detail += " (slow)"; return ST_ALARM; }
      return ST_OK;

    case CK_JSON: {
      if (code == 404) { detail = "HTTP 404, endpoint not deployed"; return ST_ALARM; }
      String st = jsonValue(body, "status");
      if (st.isEmpty()) { detail = http_ + ", no status"; return ST_DOWN; }
      detail = st;
      String v = jsonValue(body, "version"), up = jsonValue(body, "uptimeSeconds");
      String total = jsonValue(body, "total"), off = jsonValue(body, "offline");
      if (v.length()) detail += (v[0] == 'v' || v[0] == 'V') ? String(F(", ")) + v : String(F(", v")) + v;
      if (up.length()) detail += String(F(", up ")) + uptimeText(up);
      if (total.length()) detail += String(F(", ")) + total + " total";
      if (off.length() && off != "0") detail += String(F(", ")) + off + " offline";
      if (st == "ok" && code < 400) return ST_OK;
      if (st == "degraded") return ST_ALARM;
      if (code >= 400) detail += String(F(" (")) + http_ + ")";
      return ST_DOWN;
    }

    default:                                     // CK_TEXT
      detail = http_ + (body.length() ? String(F(" ")) + body : "");
      if (body == "ALARM" || code == 503) return ST_ALARM;
      if (code == 404) { detail += ", endpoint not deployed"; return ST_ALARM; }
      if (code == 200 && (body == "OK" || body.isEmpty())) return ST_OK;
      if (code >= 200 && code < 300) return ST_OK;
      return ST_ALARM;
  }
}
