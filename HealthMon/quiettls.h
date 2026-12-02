// An HTTPS client (BearSSL, certificate not checked) that keeps the display timer's and the tap sensor's interrupts
// quiet while it connects.
//
// BearSSL works on its own stack of 6200 bytes (fixed in the ESP8266 core), and the handshake uses nearly all of it.
// An interrupt borrows whatever stack is running, so the display timer (every 0.5 ms) or a knock landing during a
// handshake could overflow it: "Stack smashing detected", a crash and a restart, which also signed the settings page
// out. While connecting, the display keeps its image (the MAX7219 holds it) and only a blink waits a moment; after
// the handshake BearSSL needs far less stack, so the interrupts run again.
#pragma once
#include <WiFiClientSecureBearSSL.h>
#include <StackThunk.h>
#include "app.h"

class QuietTls : public BearSSL::WiFiClientSecure {
 public:
  QuietTls() { setInsecure(); }   // a status light: reachability matters, not the certificate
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
    tlsNoteStack(stack_thunk_get_max_usage());
    tlsQuiet(false);
  }
};
