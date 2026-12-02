// SkopGO HealthMon: an ESP8266 (Wemos D1 mini or NodeMCU) + MAX7219 8x8 red LED matrix that shows whether the
// monitored devices are fine.
//
//   every device answers OK                -> small smiley, steady
//   some device answers ALARM, none down   -> bell, steady, with rays around it blinking 2 s on / 0.5 s off
//   some device doesn't answer             -> exclamation mark, flashing 2 s on / 0.5 s off
//
// The top-right LED lights while a check runs and for 0.3 s after it, and during the 3 s start-up window.
// The bottom-right LED lights while silenced errors are hidden.
// Tapping the box (taps.cpp): 1 tap = the devices in error, 2 = the IP address, 3 = silence the current errors.
// RST: once = show the IP address, twice = setup hotspot, held 10-20 s then once more = factory reset (button.cpp).
// Without Wi-Fi (none saved, can't join it in 20 s, or lost for a minute) the setup hotspot opens by itself.
// The serial console (115200 baud) is always listening: a numbered menu (Enter redraws it).
// Wiring and setup: README.md.

#include <ESP8266WiFi.h>
#include <LittleFS.h>
#include "app.h"

static const uint32_t SETUP_WINDOW_MS = 3000;
static const uint32_t JOIN_TIMEOUT_MS = 20000;   // no address by then at start-up: the setup hotspot opens
static const uint32_t WIFI_LOST_MS    = 60000;   // Wi-Fi lost this long while monitoring: the setup hotspot opens
static const uint32_t HOLD_WAIT_MS    = 20000;   // how long to wait for the internet time to judge a RST hold
static const uint32_t ERASE_ASK_MS    = 8000;    // after a 10-20 s hold: how long a RST press confirms the reset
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
static bool     ipAfterStart  = false; // RST was pressed once: show the IP address (unless it was a 10-20 s hold)
static uint32_t joinedAt      = 0;
static uint32_t wifiLostAt    = 0;

static bool wifiReady() { return WiFi.status() == WL_CONNECTED && WiFi.localIP().isSet(); }

static void render() {
  if (displayScrolling()) return;                         // the IP address or the error list is rolling by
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
  if (silenceHidingCount()) frame[7] |= 0x01;                               // bottom-right LED: errors silenced
  displayShow(frame);
}

void requestCheck() { checkedOnce = false; }

void refreshOverall() {
  Status worst = ST_UNKNOWN;
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (!d.enabled || d.url.isEmpty()) continue;
    Status s = lastStatus[i];
    if (silenceHides(i, s)) s = ST_OK;
    if (s == ST_DOWN) worst = ST_DOWN;
    else if (s == ST_ALARM && worst != ST_DOWN) worst = ST_ALARM;
    else if (s == ST_OK && worst == ST_UNKNOWN) worst = ST_OK;
  }
  if (worst != overallStatus) {
    overallStatus = worst;
    statusSince = millis();
  }
}

void runCheck() {
  checking = true;
  render();
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (!d.enabled || d.url.isEmpty()) continue;
    String detail;
    Status s = checkDevice(d, detail);
    lastStatus[i] = s;
    lastDetail[i] = detail;
    if (consoleLog) Serial.printf("\n[check] %s -> %s (%s)\n", d.name.c_str(), statusName(s), detail.c_str());
    silenceAfterCheck(i, s);
    render();                                     // keep the flash going between devices
    consolePoll();
    buttonPoll();
    webPoll();
    while (displayScrolling()) { consolePoll(); buttonPoll(); webPoll(); delay(5); }   // let a started scroll finish smoothly
  }
  checking = false;
  uint32_t now = millis();
  lastCheckAt = now;
  checkedOnce = true;
  checkLedUntil = now + CHECK_LED_MS;
  refreshOverall();
}

static const uint8_t ERASE_X[8] = {
  0b10000001, 0b01000010, 0b00100100, 0b00011000, 0b00011000, 0b00100100, 0b01000010, 0b10000001,
};

// After a 10-20 s hold: the X flashes, and a RST press within 8 s confirms (it's seen at the next start).
static void askToErase() {
  Serial.println(F("\nRST was held 10-20 s: press RST once more within 8 s to erase every setting"));
  rstAskErase(true);
  uint32_t t0 = millis();
  while (millis() - t0 < ERASE_ASK_MS) {
    if ((millis() - t0) % 500 < 300) displayShow(ERASE_X);
    else displayAll(false);
    consolePoll();
    webPoll();
    delay(20);
  }
  rstAskErase(false);
  Serial.println(F("Not confirmed: nothing erased"));
}

// After a single RST press: wait for the internet time to tell a 10-20 s hold (factory reset) from a press (IP).
static void afterRstPress() {
  if (!ipAfterStart) return;
  int8_t v = rstHoldVerdict();
  if (v == 1) askToErase();
  if (v == -1 && millis() - joinedAt < HOLD_WAIT_MS) return;
  ipAfterStart = false;
  showIp();
}

static void watchWifi() {
  if (wifiReady()) { wifiLostAt = 0; return; }
  uint32_t now = millis();
  if (!wifiLostAt) wifiLostAt = now ? now : 1;
  else if (now - wifiLostAt > WIFI_LOST_MS) {
    Serial.println(F("\nWi-Fi lost for a minute: opening the setup hotspot"));
    portalRun(PORTAL_NO_WIFI);                    // never returns
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println("\nSkopGO HealthMon " FW_VERSION);
  uint8_t presses = rstBegin();
  LittleFS.begin();
  bool saved = settingsLoad();
  displayInit(cfg.brightness, cfg.wiring);
  displaySetRotation(cfg.rotation);
  silenceLoad();
  if (rstEraseConfirmed()) factoryReset();         // RST pressed while the X flashed: never returns
  Serial.printf("Wiring: %s\n", wiringName(cfg.wiring));
  if (presses) Serial.printf("RST pressed %u time%s\n", presses, presses == 1 ? "" : "s");

  bool asked = presses >= 2;
  bool wantSetup = asked || !saved || cfg.wifiSsid.isEmpty();
  if (presses == 1) displayGlyph('1');            // press RST again now for the setup hotspot
  else displayShow(CORNER);                       // the start-up window (and the orientation check)
  uint32_t t0 = millis();
  while (!wantSetup && millis() - t0 < SETUP_WINDOW_MS) {
    if (flashDown()) wantSetup = asked = true;
    consolePoll();
    delay(10);
  }
  rstWindowOver();
  displayShow(CORNER);
  buttonBegin();                                  // short Flash presses from now on show the IP address
  tapApply();                                     // and taps on the box work
  if (wantSetup) portalRun(asked ? PORTAL_ASKED : PORTAL_NO_WIFI);   // never returns

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.hostname("skopgo-healthmon");
  WiFi.setAutoReconnect(true);
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  timeSetup();
  webBegin(false);                                // the settings page at the board's IP
  t0 = millis();
  while (!wifiReady() && millis() - t0 < JOIN_TIMEOUT_MS) { consolePoll(); delay(50); }
  if (!wifiReady()) {
    Serial.printf("Wi-Fi: could not join %s, opening the setup hotspot\n", cfg.wifiSsid.c_str());
    portalRun(PORTAL_NO_WIFI);                    // never returns
  }
  Serial.printf("Wi-Fi: %s\n", WiFi.localIP().toString().c_str());
  joinedAt = millis();
  ipAfterStart = presses == 1;
  consoleBegin();
}

void loop() {
  if (consoleWantsPortal) portalRun(PORTAL_ASKED);   // never returns
  watchWifi();
  afterRstPress();
  buttonPoll();
  if (displayScrolling()) {                       // no checks while text rolls by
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
