// An HTTPS client (BearSSL, certificate not checked) that keeps the display timer's and the tap sensor's interrupts
// quiet while it connects.
//
// BearSSL works on its own stack (6200 bytes in the core, enlarged in monitor.cpp), and a handshake uses nearly all of it.
// An interrupt borrows whatever stack is running, so the display timer (every 0.5 ms) or a knock landing during a
// handshake could overflow it: "Stack smashing detected", a crash and a restart, which also signed the settings page
// out. While connecting, the display keeps its image (the MAX7219 holds it) and only a blink waits a moment; after
// the handshake BearSSL needs far less stack, so the interrupts run again.
#pragma once
#include <WiFiClientSecureBearSSL.h>
#include "app.h"

class QuietTls : public BearSSL::WiFiClientSecure {
 public:
  QuietTls() { setInsecure(); }   // a status light: reachability matters, not the certificate
  // HTTPClient::begin() works on a copy made by clone(): without this, the copy is a plain WiFiClientSecure and none
  // of the below runs.
  std::unique_ptr<WiFiClient> clone() const override { return std::unique_ptr<WiFiClient>(new QuietTls(*this)); }
  ~QuietTls() override { tlsNoteError(getLastSSLError()); }   // e.g. "record too large": monitor.cpp asks again
  int connect(IPAddress ip, uint16_t port) override {
    tlsQuiet(true);
    int r = BearSSL::WiFiClientSecure::connect(ip, port);
    done();
    return r;
  }
  int connect(const String& host, uint16_t port) override {
    tlsQuiet(true);
    int r = BearSSL::WiFiClientSecure::connect(host, port);
    done();
    return r;
  }
  int connect(const char* name, uint16_t port) override {
    tlsQuiet(true);
    int r = BearSSL::WiFiClientSecure::connect(name, port);
    done();
    return r;
  }

 private:
  void done() {
    tlsNoteStack(0);                             // measured over the whole (enlarged) stack: monitor.cpp
    tlsQuiet(false);
  }
};
