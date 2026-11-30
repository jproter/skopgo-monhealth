// Asking one monitored device how it is.
//
//   no answer (timeout, refused, Wi-Fi down)  -> DOWN
//   body "ALARM" (JOTA2 sends it with 503)    -> ALARM
//   HTTP 2xx                                  -> OK
//   any other HTTP status                     -> ALARM (it answered, but not healthy)
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
#include <memory>
#include "app.h"

static const uint16_t HTTP_TIMEOUT_MS = 4000;   // longer than this without an answer counts as "no answer"

const char* statusName(Status s) {
  switch (s) {
    case ST_OK:    return "OK";
    case ST_ALARM: return "ALARM";
    case ST_DOWN:  return "DOWN";
    default:       return "-";
  }
}

Status checkDevice(const Device& d, String& detail) {
  if (WiFi.status() != WL_CONNECTED) {
    detail = "Wi-Fi not connected";
    return ST_DOWN;
  }

  std::unique_ptr<WiFiClient> client;
  if (d.url.startsWith("https://")) {
    auto* tls = new BearSSL::WiFiClientSecure();
    tls->setInsecure();                          // a status light: reachability matters, not the certificate
    client.reset(tls);
  } else {
    client.reset(new WiFiClient());
  }
  client->setTimeout(HTTP_TIMEOUT_MS);

  HTTPClient http;
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setReuse(false);
  if (!http.begin(*client, d.url)) {
    detail = "bad URL";
    return ST_DOWN;
  }
  int code = http.GET();
  if (code <= 0) {
    detail = HTTPClient::errorToString(code);
    http.end();
    return ST_DOWN;
  }
  String body;
  int size = http.getSize();
  if (size >= 0 && size <= 64) body = http.getString();   // only short answers like "OK" / "ALARM"
  http.end();
  body.trim();

  detail = String("HTTP ") + code + (body.length() ? " " + body : "");
  if (body == "ALARM") return ST_ALARM;
  if (code >= 200 && code < 300) return ST_OK;
  return ST_ALARM;
}
