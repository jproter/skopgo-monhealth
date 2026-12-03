// SkopGO HealthMon: an ESP8266 (Wemos D1 mini or NodeMCU) + MAX7219 8x8 red LED matrix that shows whether the
// monitored devices are fine.
//
//   every device answers OK                -> small smiley, steady
//   some device answers ALARM, none down   -> bell, steady, with rays around it blinking 2 s on / 0.5 s off
//   some device doesn't answer             -> exclamation mark, flashing 2 s on / 0.5 s off
//   starting, until the first round of checks ends -> a square on the outermost LEDs, steady
//   the board lost its Wi-Fi               -> the Wi-Fi symbol struck through, blinking; checks pause and each
//                                             device keeps its last result (it can't tell them from the lost Wi-Fi)
// (the defaults: each image, whether it blinks, and the three blink types' timings are set on the settings page)
//
// The top-right LED lights (or blinks, cfg.checkLed) while a check runs, and for 0.3 s after it.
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
static const uint32_t PREVIEW_MS      = 8000;    // a status image tried from the settings page stays this long
static const uint32_t CHECK_LED_MS    = 300;
static const uint16_t NO_WIFI_ON_MS   = 600;     // the crossed Wi-Fi symbol: 0.6 s on, 0.4 s off
static const uint16_t NO_WIFI_OFF_MS  = 400;
static const uint8_t  BLANK[8]        = {0};

Status   overallStatus = ST_UNKNOWN;
Status   lastStatus[MAX_DEVICES];
String   lastDetail[MAX_DEVICES];
uint32_t lastCheckAt = 0;
static bool     checkedOnce   = false;
static bool     firstRoundDone = false;  // until then the start-up image shows
static bool     checking      = false;
static uint32_t checkLedUntil = 0;
static bool     ipAfterStart  = false; // RST was pressed once: show the IP address (unless it was a 10-20 s hold)
static uint32_t joinedAt      = 0;
static uint32_t wifiLostAt    = 0;

static bool wifiReady() { return WiFi.status() == WL_CONNECTED && WiFi.localIP().isSet(); }

static Indication previewInd;          // a status image tried from the settings page
static BlinkType previewBlink;
static uint32_t previewUntil = 0;      // 0 = no preview

void previewIndication(const Indication& ind, const BlinkType& bt) {
  previewInd = ind;
  previewBlink = bt;
  previewUntil = millis() + PREVIEW_MS;
  if (!previewUntil) previewUntil = 1;
}

// The image for the overall result (cfg.ind, drawn on the settings page), blinking by its blink type. The display's
// timer does the blinking, so it keeps its beat during slow checks; the same image again changes nothing.
static void render() {
  if (displayScrolling()) return;                         // the IP address or the error list is rolling by
  uint32_t now = millis();
  bool preview = previewUntil && (int32_t)(previewUntil - now) > 0;
  if (!preview) previewUntil = 0;
  if (!preview && wifiLostAt) {                           // no Wi-Fi: the devices' results would mean nothing
    displayBlink(WIFI_CROSSED, BLANK, NO_WIFI_ON_MS, NO_WIFI_OFF_MS);
    displayCheckLed(0, 0, 0);
    return;
  }
  const Indication* ind = nullptr;
  if (preview) ind = &previewInd;
  else if (!firstRoundDone) ind = &cfg.ind[IND_START];   // starting: no result yet
  else if (overallStatus == ST_OK) ind = &cfg.ind[IND_OK];
  else if (overallStatus == ST_ALARM) ind = &cfg.ind[IND_ALARM];
  else if (overallStatus == ST_DOWN) ind = &cfg.ind[IND_DOWN];
  uint8_t on[8] = {0}, off[8] = {0};                     // nothing monitored yet: blank, only the check LED
  uint16_t onMs = 0, offMs = 0;
  if (ind) {
    memcpy(on, ind->on, 8);
    if (ind->blink) {
      const BlinkType& bt = preview ? previewBlink : cfg.blinks[ind->type];
      memcpy(off, ind->off, 8);
      onMs = bt.onMs;
      offMs = bt.offMs;
    }
  }
  if (!preview && silenceHidingCount()) { on[7] |= 0x01; off[7] |= 0x01; }   // bottom-right LED: errors silenced
  displayBlink(on, off, onMs, offMs);

  uint8_t led = 0;                                        // top-right LED: a check is running (cfg.checkLed)
  uint16_t ledOn = 0, ledOff = 0;
  if (!preview && cfg.checkLed) {
    if (checking && cfg.checkLed >= 2) {
      led = 2;
      ledOn = cfg.blinks[cfg.checkLed - 2].onMs;
      ledOff = cfg.blinks[cfg.checkLed - 2].offMs;
    } else if (checking || (int32_t)(checkLedUntil - now) > 0) {
      led = 1;
    }
  }
  displayCheckLed(led, ledOn, ledOff);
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
  overallStatus = worst;
}

// How bad a result is: OK < ALARM < DOWN (not yet checked counts as OK).
static uint8_t severity(Status s) { return s == ST_DOWN ? 2 : s == ST_ALARM ? 1 : 0; }

// Waits between tries, with the page, the serial menu, the button and the display still answering.
static void waitAlive(uint32_t ms) {
  uint32_t t0 = millis();
  while (millis() - t0 < ms) {
    consolePoll();
    buttonPoll();
    webPoll();
    render();
    delay(20);
  }
}

// One error is not enough: a single slow answer or lost packet must not light an alarm. A result worse than the
// device's last one (OK -> alarm, OK -> offline, alarm -> offline) is checked again, up to cfg.retries more times,
// RETRY_GAP_MS apart; the first try that comes back no worse ends it. A device already in that state, or getting
// better, isn't asked again (a device that is really down would slow every round).
static const uint32_t RETRY_GAP_MS = 3000;

static Status checkConfirmed(uint8_t i, String& detail) {
  const Device& d = cfg.dev[i];
  Status s = checkDevice(d, detail);
  uint8_t tries = 1;
  while (severity(s) > severity(lastStatus[i]) && tries <= cfg.retries && WiFi.status() == WL_CONNECTED) {
    if (consoleLog)
      Serial.printf_P(PSTR("\n[check] %s -> %s (%s): trying again (%u of %u)\n"), d.name.c_str(), statusName(s),
                      detail.c_str(), tries, cfg.retries);
    waitAlive(RETRY_GAP_MS);
    s = checkDevice(d, detail);
    tries++;
  }
  if (tries > 1) {
    if (severity(s) > severity(lastStatus[i])) detail += String(F(" (same in ")) + tries + F(" tries)");
    else detail += String(F(" (try ")) + tries + F(" of ") + (cfg.retries + 1) + ")";
  }
  return s;
}

void runCheck() {
  checking = true;
  render();
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    const Device& d = cfg.dev[i];
    if (!d.enabled || d.url.isEmpty()) { historyIdle(i); continue; }
    if (!wifiReady()) break;                      // Wi-Fi lost: stop the round, the devices keep their last result
    String detail;
    uint32_t startedMs = millis();
    Status s = checkConfirmed(i, detail);
    if (!wifiReady()) break;                      // it went during this check: the failure says nothing about the device
    historyNoteCheck(i, lastStatus[i], s, startedMs);
    lastStatus[i] = s;
    lastDetail[i] = detail;
    if (consoleLog)
      Serial.printf_P(PSTR("\n[check] %s -> %s (%s) [free %u, biggest block %u, TLS stack peak %lu]\n"), d.name.c_str(),
                      statusName(s), detail.c_str(), ESP.getFreeHeap(), ESP.getMaxFreeBlockSize(), (unsigned long)tlsStackPeak());
    silenceAfterCheck(i, s);
    render();                                     // keep the flash going between devices
    consolePoll();
    buttonPoll();
    webPoll();
    while (displayScrolling()) { consolePoll(); buttonPoll(); webPoll(); delay(5); }   // let a started scroll finish smoothly
  }
  checking = false;
  if (!wifiReady()) {                             // cut short: check everything again once the Wi-Fi is back
    checkedOnce = false;
    render();
    return;
  }
  uint32_t now = millis();
  lastCheckAt = now;
  checkedOnce = true;
  firstRoundDone = true;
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

// Wi-Fi lost: the display shows the crossed Wi-Fi symbol and checks pause (render, loop); back: a check at once.
static void watchWifi() {
  if (wifiReady()) {
    if (wifiLostAt) {
      Serial.printf_P(PSTR("\nWi-Fi back after %lu s: checking again\n"), (unsigned long)((millis() - wifiLostAt) / 1000));
      if (millis() - wifiLostAt >= 10000)         // short drops are logged once it's back
        logEvent(LOG_ERROR, String(F("Wi-Fi lost for ")) + (millis() - wifiLostAt) / 1000 + F(" s"));
      requestCheck();
    }
    wifiLostAt = 0;
    return;
  }
  uint32_t now = millis();
  if (!wifiLostAt) {
    wifiLostAt = now ? now : 1;
    Serial.println(F("\nWi-Fi lost: checks paused"));
  } else if (now - wifiLostAt > WIFI_LOST_MS) {
    Serial.println(F("\nWi-Fi lost for a minute: opening the setup hotspot"));
    portalRun(PORTAL_NO_WIFI);                    // never returns
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println(F("\nSkopGO HealthMon " FW_VERSION));
  // BearSSL's stack, enlarged and taken once now while memory is still in one piece, and kept: otherwise every HTTPS
  // check takes it and gives it back, and the holes left between other allocations can leave no block big enough
  // for the next connection (out of memory, a crash). See monitor.cpp.
  tlsStackInit();
  for (auto& s : lastDetail) s.reserve(64);       // each check's answer is copied into this room, not a new block
  uint8_t presses = rstBegin();
  LittleFS.begin();
  bool saved = settingsLoad();
  displayInit(cfg.brightness, cfg.wiring);
  displaySetRotation(cfg.rotation);
  silenceLoad();
  historyBegin();                                 // failures still open when the board went down: "reset"
  if (rstEraseConfirmed()) factoryReset();         // RST pressed while the X flashed: never returns
  Serial.printf_P(PSTR("Wiring: %s\n"), wiringName(cfg.wiring));
  if (presses) Serial.printf_P(PSTR("RST pressed %u time%s\n"), presses, presses == 1 ? "" : "s");

  bool asked = presses >= 2;
  bool wantSetup = asked || !saved || cfg.wifiSsid.isEmpty();
  render();                                       // the start-up image, through the start-up window and joining
                                                  // the Wi-Fi (RST again in the window: the setup hotspot)
  uint32_t t0 = millis();
  while (!wantSetup && millis() - t0 < SETUP_WINDOW_MS) {
    if (flashDown()) wantSetup = asked = true;
    consolePoll();
    delay(10);
  }
  rstWindowOver();
  buttonBegin();                                  // short Flash presses from now on show the IP address
  tapApply();                                     // and taps on the box work
  if (wantSetup) portalRun(asked ? PORTAL_ASKED : PORTAL_NO_WIFI);   // never returns

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  // 802.11g, not n: the ESP8266's Wi-Fi driver crashed now and then (Exception 29 in ieee80211_setup_ratetable, while
  // reading a router's beacons) when it set up 802.11n rates. A status light's few small requests don't need n speed.
  WiFi.setPhyMode(WIFI_PHY_MODE_11G);
  WiFi.hostname("skopgo-healthmon");
  WiFi.setAutoReconnect(true);
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  timeSetup();
  webBegin(false);                                // the settings page at the board's IP
  t0 = millis();
  while (!wifiReady() && millis() - t0 < JOIN_TIMEOUT_MS) { consolePoll(); delay(50); }
  if (!wifiReady()) {
    Serial.printf_P(PSTR("Wi-Fi: could not join %s, opening the setup hotspot\n"), cfg.wifiSsid.c_str());
    portalRun(PORTAL_NO_WIFI);                    // never returns
  }
  Serial.printf_P(PSTR("Wi-Fi: %s\n"), WiFi.localIP().toString().c_str());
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
  if (!wifiLostAt && (!checkedOnce || millis() - lastCheckAt >= cfg.checkEverySec * 1000UL)) runCheck();
  historyPoll();
  if (!wifiLostAt) updateLoop();                  // the daily update check would only fail
  consolePoll();
  buttonPoll();
  webPoll();
  render();
  delay(20);
}
