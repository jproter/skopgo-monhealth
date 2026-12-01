// SkopGO HealthMon: a NodeMCU (ESP8266) + MAX7219 8x8 red LED matrix that shows whether the monitored devices are fine.
//
//   every device answers OK                -> small smiley, steady
//   some device answers ALARM, none down   -> bell, steady, with rays around it blinking 2 s on / 0.5 s off
//   some device doesn't answer             -> exclamation mark, flashing 2 s on / 0.5 s off
//
// The top-right LED lights while a check runs and for 0.3 s after it.
// Press Flash in the first 3 s after power-up (while the top-right LED is lit) to open the setup portal.
// The serial console (115200 baud) is always listening: a numbered menu (Enter redraws it).
// Wiring and setup: README.md.

#include <ESP8266WiFi.h>
#include <LittleFS.h>
#include "app.h"

static const uint8_t  PIN_FLASH       = D3;      // the NodeMCU's Flash button (GPIO0), active LOW
static const uint32_t SETUP_WINDOW_MS = 3000;
static const uint32_t FLASH_ON_MS     = 2000;
static const uint32_t FLASH_OFF_MS    = 500;
static const uint32_t CHECK_LED_MS    = 300;

Status   overallStatus = ST_UNKNOWN;
Status   lastStatus[MAX_DEVICES];
String   lastDetail[MAX_DEVICES];
static uint32_t statusSince   = 0;     // the flash starts "on" when the status changes
uint32_t lastCheckAt = 0;
static bool     checkedOnce   = false;
static bool     checking      = false;
static uint32_t checkLedUntil = 0;

// ---------------------------------------------------------------- Flash button after start-up
// An interrupt times each press, so a press during a slow check isn't missed. 0.5 to 2 s scrolls the IP address.
static volatile uint32_t btnDownAt = 0, btnHeldMs = 0;
static volatile bool btnEvent = false;

IRAM_ATTR static void btnIsr() {
  uint32_t now = micros();
  if (digitalRead(PIN_FLASH) == LOW) {
    btnDownAt = now ? now : 1;
  } else if (btnDownAt) {
    btnHeldMs = (now - btnDownAt) / 1000;
    btnDownAt = 0;
    btnEvent = true;
  }
}

void buttonBegin() {
  attachInterrupt(digitalPinToInterrupt(PIN_FLASH), btnIsr, CHANGE);
}

void buttonPoll() {
  if (!btnEvent) return;
  noInterrupts();
  uint32_t held = btnHeldMs;
  btnEvent = false;
  interrupts();
  if (held < 500 || held > 2000) return;                  // bounces and long presses do nothing
  IPAddress ip = consoleInPortal ? WiFi.softAPIP() : WiFi.localIP();
  String text = (consoleInPortal || WiFi.status() == WL_CONNECTED) ? ip.toString() : String("0.0.0.0");
  Serial.printf("\n[button] showing %s\n", text.c_str());
  displayScroll("  " + text);
}

static void render() {
  if (displayScrolling()) return;                         // the IP address is rolling by
  uint32_t now = millis();
  uint8_t frame[8] = {0};
  const uint8_t* shape = nullptr;
  bool flashes = false;
  switch (overallStatus) {
    case ST_OK:    shape = SMILEY; break;
    case ST_ALARM: shape = BELL; break;          // the rays blink below
    case ST_DOWN:  shape = EXCLAMATION; flashes = true; break;
    default:       break;                         // nothing monitored yet: only the check LED
  }
  bool on = (now - statusSince) % (FLASH_ON_MS + FLASH_OFF_MS) < FLASH_ON_MS;
  if (shape && (!flashes || on)) memcpy(frame, shape, 8);
  if (overallStatus == ST_ALARM && on)
    for (uint8_t r = 0; r < 8; r++) frame[r] |= BELL_RAYS[r];
  if (checking || (int32_t)(checkLedUntil - now) > 0) frame[0] |= 0x01;   // top-right LED
  displayShow(frame);
}

static void runCheck() {
  checking = true;
  render();
  Status worst = ST_UNKNOWN;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (!d.enabled || d.url.isEmpty()) continue;
    String detail;
    Status s = checkDevice(d, detail);
    lastStatus[i] = s;
    lastDetail[i] = detail;
    if (consoleLog) Serial.printf("\n[check] %s -> %s (%s)\n", d.name.c_str(), statusName(s), detail.c_str());
    if (s == ST_DOWN) worst = ST_DOWN;
    else if (s == ST_ALARM && worst != ST_DOWN) worst = ST_ALARM;
    else if (s == ST_OK && worst == ST_UNKNOWN) worst = ST_OK;
    render();                                     // keep the flash going between devices
    consolePoll();
    buttonPoll();
    webPoll();
    while (displayScrolling()) { consolePoll(); webPoll(); delay(5); }   // let a started IP scroll finish smoothly
  }
  checking = false;
  uint32_t now = millis();
  lastCheckAt = now;
  checkedOnce = true;
  checkLedUntil = now + CHECK_LED_MS;
  if (worst != overallStatus) {
    overallStatus = worst;
    statusSince = now;
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println("\nSkopGO HealthMon " FW_VERSION);
  LittleFS.begin();
  bool saved = settingsLoad();
  displayInit(cfg.brightness);
  displaySetRotation(cfg.rotation);
  displayShow(CORNER);                            // the setup window (and the orientation check)
  pinMode(PIN_FLASH, INPUT_PULLUP);

  bool wantSetup = !saved || cfg.wifiSsid.isEmpty();
  uint32_t t0 = millis();
  while (!wantSetup && millis() - t0 < SETUP_WINDOW_MS) {
    if (digitalRead(PIN_FLASH) == LOW) wantSetup = true;
    consolePoll();
    delay(10);
  }
  buttonBegin();                                  // short presses from now on show the IP address
  if (wantSetup) portalRun();                     // never returns

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.hostname("skopgo-healthmon");
  WiFi.setAutoReconnect(true);
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  timeSetup();
  webBegin(false);                                // the settings page at the board's IP
  t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) { consolePoll(); delay(50); }
  Serial.printf("Wi-Fi: %s\n", WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "not connected yet");
  consoleBegin();
}

void loop() {
  if (consoleWantsPortal) portalRun();            // never returns
  buttonPoll();
  if (displayScrolling()) {                       // no checks while the IP address rolls by
    consolePoll();
    webPoll();
    delay(5);
    return;
  }
  if (!checkedOnce || millis() - lastCheckAt >= cfg.checkEverySec * 1000UL) runCheck();
  updateLoop();
  consolePoll();
  buttonPoll();
  webPoll();
  render();
  delay(20);
}
