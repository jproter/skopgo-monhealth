// MAX7219 8x8 red LED matrix, driven by bit-banging (no library).
//
// Supplied with 5 V, the MAX7219 is only sure to read an input as high above 3.5 V, and the ESP8266 sends 3.3 V. With
// the module on a NodeMCU's VIN (behind a diode, about 4.5 V) that's enough; on a D1 mini's 5V pin the high is
// marginal and the chip misreads a bit now and then: a single LED wrongly on or off. Nothing in software raises the
// voltage, so instead every misread is made too short to see. A hardware timer is the only thing that talks to the
// chip: it sends one row every 0.5 ms, so the whole image is rewritten every 4 ms (the eye averages that, as it does
// the chip's own multiplexing), and the rest of the program only changes the image in memory.
#include <vector>
#include "app.h"

// ---------------------------------------------------------------- wiring (cfg.wiring, set by displayInit)
// Soldered D1 mini: its D2, D3, D4, G and 5V pins line up with the module's CLK, CS, DIN, GND and VCC.
// D3 (GPIO0) and D4 (GPIO2) must be high at power-up; the D1 mini's pull-ups keep them so, as the MAX7219's inputs
// don't pull. The chip samples them only at power-up and on the RST pin, so CS resting low while running is fine.
// D4 also drives the D1 mini's blue LED (lit when low), so DIN rests high between transfers.

// ---------------------------------------------------------------- orientation
// At power-up only the top-right LED lights for 3 s. If another corner lights, change these until it is top-right
// and the shapes read upright.
static const bool TRANSPOSE = false;   // swap rows and columns
static const bool FLIP_X    = false;   // mirror left <-> right
static const bool FLIP_Y    = false;   // mirror top <-> bottom

// ---------------------------------------------------------------- shapes (row 0 = top; bit 7 = left column)
// The top-right LED (row 0, bit 0) stays free for the check blink.
const uint8_t SMILEY[8] = {
  0b00000000,
  0b00000000,
  0b00100100,   //   X  X
  0b00000000,
  0b01000010,   //  X    X
  0b00111100,   //   XXXX
  0b00000000,
  0b00000000,
};
const uint8_t EXCLAMATION[8] = {
  0b00111100,   //   XXXX
  0b00111100,   //   XXXX
  0b00111100,   //   XXXX
  0b00011000,   //    XX
  0b00011000,   //    XX
  0b00000000,
  0b00011000,   //    XX
  0b00011000,   //    XX
};
const uint8_t BELL[8] = {           // alarm: stays lit
  0b00000000,
  0b00000000,
  0b00011000,   //    XX
  0b00111100,   //   XXXX
  0b00111100,   //   XXXX
  0b00111100,   //   XXXX
  0b01111110,   //  XXXXXX
  0b00011000,   //    XX
};
const uint8_t BELL_RAYS[8] = {      // alarm: blink around the bell (2 s on / 0.5 s off)
  0b00011000,   //    XX        top ray
  0b10000001,   // X      X     diagonal rays
  0b01000010,   //  X    X
  0b00000000,
  0b10000001,   // X      X     side rays
  0b00000000,
  0b00000000,
  0b00000000,
};
const uint8_t WIFI_ICON[8] = {      // setup portal running
  0b00000000,
  0b00111100,   //   XXXX
  0b01000010,   //  X    X
  0b10011001,   // X  XX  X
  0b00100100,   //   X  X
  0b00000000,
  0b00011000,   //    XX
  0b00011000,   //    XX
};
const uint8_t WIFI_CROSSED[8] = {   // Wi-Fi lost: the Wi-Fi symbol struck through (a gap each side of the line)
  0b10000000,   // X
  0b01011100,   //  X XXX
  0b00100010,   //   X   X
  0b10010001,   // X  X   X
  0b00101000,   //   X X
  0b00000100,   //      X
  0b00011010,   //    XX X
  0b00011001,   //    XX  X
};
const uint8_t ARROW_DOWN[8] = {     // installing an update
  0b00011000,   //    XX
  0b00011000,   //    XX
  0b00011000,   //    XX
  0b01111110,   //  XXXXXX
  0b00111100,   //   XXXX
  0b00011000,   //    XX
  0b00000000,
  0b01111110,   //  XXXXXX
};
const uint8_t CORNER[8] = {0b00000001, 0, 0, 0, 0, 0, 0, 0};

// What was last asked for, before rotation (redrawn on a rotation change).
static uint8_t lastOn[8], lastOff[8];
static uint16_t lastOnMs = 0, lastOffMs = 0;  // 0 = steady: only lastOn
static uint8_t lastLedMode = 0;
static uint16_t lastLedOn = 0, lastLedOff = 0;
static uint8_t quarterTurns = 0;              // image rotation: 0, 1 = 90 clockwise, 2 = 180, 3 = 90 counter-clockwise

// What the timer keeps sending: two images as they go to the chip (after rotation), and its set-up. It alternates
// between them itself, so a blink keeps its beat while the main loop waits on a slow check. Times are in timer ticks
// (0.5 ms); counters count down rather than using %, which would be a library call from flash.
static volatile uint8_t rowsA[8], rowsB[8];   // the ON image, and the OFF one
static volatile uint16_t ticksA = 0, ticksB = 0;   // ticksB 0 = steady: only rowsA
static volatile uint16_t ticksLeft = 0;
static volatile bool showingB = false;
static volatile uint8_t ledRow = 0, ledMask = 0;   // the check LED (the image's top-right LED) once rotated
static volatile uint8_t ledMode = 0;          // 0 = not shown, 1 = lit, 2 = blinking
static volatile uint16_t ledTicksOn = 0, ledTicksOff = 0, ledLeft = 0;
static volatile bool ledDark = false;
static volatile uint8_t brightnessNow = 4;
static volatile uint8_t testMode = 0;         // 1 = the chip's own test: every LED at full brightness
static volatile uint8_t tick = 0;
static volatile uint8_t setupStep = 0;        // which set-up command goes next (0-4)
static volatile bool frozen = false;          // nothing is sent (diagnostic)
static uint32_t maskDin, maskClk, maskCs;
static bool dinRestsHigh = true;

int16_t rotationDegrees(long degrees) {
  long q = ((degrees % 360) + 360 + 45) % 360 / 90;   // nearest quarter turn, clockwise
  return q == 3 ? -90 : (int16_t)(q * 90);
}

// The image as it goes to the chip: rotated (and turned by the orientation constants above).
static void rotateInto(const uint8_t frame[8], volatile uint8_t out[8]) {
  for (uint8_t pr = 0; pr < 8; pr++) {
    uint8_t bits = 0;
    for (uint8_t pc = 0; pc < 8; pc++) {
      uint8_t r = pr, c = pc;
      if (TRANSPOSE) { uint8_t t = r; r = c; c = t; }
      if (FLIP_X) c = 7 - c;
      if (FLIP_Y) r = 7 - r;
      uint8_t sr = r, sc = c;                 // the frame pixel that lands at (r, c) once the image is rotated
      switch (quarterTurns) {
        case 1: sr = 7 - c; sc = r;     break;  //  90 clockwise
        case 2: sr = 7 - r; sc = 7 - c; break;  // 180
        case 3: sr = c;     sc = 7 - r; break;  //  90 counter-clockwise
      }
      if (frame[sr] & (0x80 >> sc)) bits |= (0x80 >> pc);
    }
    out[pr] = bits;
  }
}

static void placeCheckLed() {
  uint8_t rows[8];
  rotateInto(CORNER, rows);
  for (uint8_t r = 0; r < 8; r++) if (rows[r]) { ledRow = r; ledMask = rows[r]; }
}

static uint16_t ticksOf(uint16_t ms) { return ms > 30000 ? 60000 : ms * 2; }

void displaySetRotation(int16_t degrees) {
  int16_t d = rotationDegrees(degrees);
  quarterTurns = d == -90 ? 3 : d / 90;
  placeCheckLed();
  rotateInto(lastOn, rowsA);
  rotateInto(lastOff, rowsB);
}

static inline void IRAM_ATTR waitCycles(uint32_t n) {
  uint32_t start = esp_get_cycle_count();
  while (esp_get_cycle_count() - start < n) {}
}

static const uint32_t SETTLE = F_CPU / 1000000;   // 1 us: DIN settles before each clock edge
static const uint32_t PULSE  = F_CPU / 5000000;   // 0.2 us: CLK and LOAD stay high (the MAX7219 needs 50 ns)

// One 16-bit command. LOAD rests low and only rises at the end: the chip acts on the last 16 bits on that edge.
static void IRAM_ATTR sendWord(uint8_t reg, uint8_t data) {
  uint16_t w = ((uint16_t)reg << 8) | data;
  for (int8_t i = 15; i >= 0; i--) {
    if (w & (1u << i)) GPOS = maskDin; else GPOC = maskDin;
    waitCycles(SETTLE);
    GPOS = maskClk;
    waitCycles(PULSE);
    GPOC = maskClk;
  }
  waitCycles(SETTLE);
  GPOS = maskCs;
  waitCycles(PULSE);
  GPOC = maskCs;
  if (dinRestsHigh) GPOS = maskDin;
}

// Every 0.5 ms (hardware timer 1, so it keeps going while the main loop waits on a slow check): one row, and on every
// 8th tick one set-up command as well. The whole image is sent again every 4 ms and the set-up every 20 ms, so a bit
// the chip misreads is put right before the eye can see it. About 25 us of sending per tick.
static void IRAM_ATTR refreshIsr() {
  if (frozen) return;
  if (ticksB) {                               // a blink: switch image when this one's time is up
    if (ticksLeft) ticksLeft = ticksLeft - 1;
    else { showingB = !showingB; ticksLeft = showingB ? ticksB : ticksA; }
  }
  if (ledMode == 2) {
    if (ledLeft) ledLeft = ledLeft - 1;
    else { ledDark = !ledDark; ledLeft = ledDark ? ledTicksOff : ledTicksOn; }
  }
  uint8_t t = tick++;
  uint8_t row = t & 7;
  uint8_t bits = (ticksB && showingB) ? rowsB[row] : rowsA[row];
  if (row == ledRow && (ledMode == 1 || (ledMode == 2 && !ledDark))) bits |= ledMask;
  sendWord(row + 1, bits);
  if (row == 7) {                             // (a counter rather than % 5: no library call from flash in here)
    uint8_t step = setupStep;
    setupStep = step >= 4 ? 0 : step + 1;
    switch (step) {
      case 0: sendWord(0x0F, testMode); break;            // display test off (or on, for the test)
      case 1: sendWord(0x09, 0x00); break;                // no BCD decode: raw LEDs
      case 2: sendWord(0x0B, 0x07); break;                // scan all 8 rows
      case 3: sendWord(0x0A, brightnessNow & 0x0F); break;
      case 4: sendWord(0x0C, 0x01); break;                // normal operation (not shut down)
    }
  }
}

void displayInit(uint8_t brightness, uint8_t wiring) {
  uint8_t din, clk, cs;
  if (wiring == WIRING_WIRED) { din = D7; clk = D5; cs = D6; dinRestsHigh = false; }
  else                        { din = D4; clk = D2; cs = D3; dinRestsHigh = true; }
  maskDin = 1u << din;
  maskClk = 1u << clk;
  maskCs = 1u << cs;
  digitalWrite(cs, LOW);
  digitalWrite(clk, LOW);
  digitalWrite(din, dinRestsHigh ? HIGH : LOW);
  pinMode(din, OUTPUT);
  pinMode(clk, OUTPUT);
  pinMode(cs, OUTPUT);
  brightnessNow = brightness;
  for (uint8_t r = 0; r < 8; r++) rowsA[r] = rowsB[r] = 0;
  placeCheckLed();
  timer1_attachInterrupt(refreshIsr);
  timer1_enable(TIM_DIV16, TIM_EDGE, TIM_LOOP);   // 80 MHz / 16 = 5 MHz
  timer1_write(2500);                             // 0.5 ms
}

void displaySetBrightness(uint8_t brightness) {
  brightnessNow = brightness;
}

void displayFreeze(bool on) {
  frozen = on;
}

void displayQuiet(bool on) {
  if (on) {
    timer1_disable();                         // not even the interrupt's entry runs: no stack borrowed at all
  } else {
    timer1_enable(TIM_DIV16, TIM_EDGE, TIM_LOOP);
    timer1_write(2500);
  }
}

// Lights the matrix in four steps, printing each on the serial port. Takes about 8 s, then shows what it showed before.
void displayTest() {
  Serial.println(F("\n[display] test 1/4: all LEDs at full brightness (the chip's own test mode), 3 s"));
  uint16_t keepB = ticksB;
  uint8_t keepLed = ledMode;
  ticksB = 0;                                 // the steps below are steady, with no check LED over them
  ledMode = 0;
  testMode = 1;
  delay(3000);
  testMode = 0;
  Serial.println(F("[display] test 2/4: each row, top to bottom"));
  for (uint8_t r = 0; r < 8; r++) {
    for (uint8_t i = 0; i < 8; i++) rowsA[i] = i == r ? 0xFF : 0x00;
    delay(200);
  }
  Serial.println(F("[display] test 3/4: each column, left to right"));
  for (uint8_t c = 0; c < 8; c++) {
    for (uint8_t i = 0; i < 8; i++) rowsA[i] = 0x80 >> c;
    delay(200);
  }
  Serial.printf_P(PSTR("[display] test 4/4: all LEDs at the set brightness (%u of 15), 2 s\n"), brightnessNow);
  for (uint8_t i = 0; i < 8; i++) rowsA[i] = 0xFF;
  delay(2000);
  Serial.println(F("[display] test done"));
  rotateInto(lastOn, rowsA);
  ticksB = keepB;
  ledMode = keepLed;
}

void displayBlink(const uint8_t on[8], const uint8_t off[8], uint16_t onMs, uint16_t offMs) {
  if (!onMs || !offMs) { offMs = onMs = 0; off = on; }
  bool same = onMs == lastOnMs && offMs == lastOffMs && !memcmp(on, lastOn, 8) && !memcmp(off, lastOff, 8);
  if (same) return;                           // called over and over with the same: keep the beat going
  if (on != lastOn) memcpy(lastOn, on, 8);
  if (off != lastOff) memcpy(lastOff, off, 8);
  lastOnMs = onMs;
  lastOffMs = offMs;
  ticksB = 0;                                 // the timer shows A alone while the images change
  rotateInto(lastOn, rowsA);
  rotateInto(lastOff, rowsB);
  showingB = false;                           // a new image starts with its ON half
  ticksA = ticksOf(onMs);
  ticksLeft = ticksA;
  ticksB = ticksOf(offMs);
}

void displayCheckLed(uint8_t mode, uint16_t onMs, uint16_t offMs) {
  if (mode == 2 && (!onMs || !offMs)) mode = 1;
  if (mode == lastLedMode && (mode != 2 || (onMs == lastLedOn && offMs == lastLedOff))) return;
  lastLedMode = mode;
  lastLedOn = onMs;
  lastLedOff = offMs;
  ledMode = 0;
  ledTicksOn = ticksOf(onMs);
  ledTicksOff = ticksOf(offMs);
  ledDark = false;
  ledLeft = ledTicksOn;
  ledMode = mode;
}

void displayShow(const uint8_t frame[8]) {
  displayCheckLed(0, 0, 0);
  displayBlink(frame, frame, 0, 0);
}

// ---------------------------------------------------------------- scrolling text (the IP address, the error list)
// The classic 5x7 font (as in Adafruit GFX, BSD licence) for printable ASCII 32-126: 5 columns per character, bit 0 =
// top row. g, p, q and y reach into row 7. Each character is drawn only as wide as its ink, with one blank column after
// it; a space is 3 columns.
static const uint8_t FONT5X7[95][5] PROGMEM = {
  {0x00, 0x00, 0x00, 0x00, 0x00},   //  
  {0x00, 0x00, 0x5F, 0x00, 0x00},   // !
  {0x00, 0x07, 0x00, 0x07, 0x00},   // "
  {0x14, 0x7F, 0x14, 0x7F, 0x14},   // #
  {0x24, 0x2A, 0x7F, 0x2A, 0x12},   // $
  {0x23, 0x13, 0x08, 0x64, 0x62},   // %
  {0x36, 0x49, 0x56, 0x20, 0x50},   // &
  {0x00, 0x08, 0x07, 0x03, 0x00},   // quote
  {0x00, 0x1C, 0x22, 0x41, 0x00},   // (
  {0x00, 0x41, 0x22, 0x1C, 0x00},   // )
  {0x2A, 0x1C, 0x7F, 0x1C, 0x2A},   // *
  {0x08, 0x08, 0x3E, 0x08, 0x08},   // +
  {0x00, 0x80, 0x70, 0x30, 0x00},   // ,
  {0x08, 0x08, 0x08, 0x08, 0x08},   // -
  {0x00, 0x00, 0x60, 0x60, 0x00},   // .
  {0x20, 0x10, 0x08, 0x04, 0x02},   // /
  {0x3E, 0x51, 0x49, 0x45, 0x3E},   // 0
  {0x00, 0x42, 0x7F, 0x40, 0x00},   // 1
  {0x72, 0x49, 0x49, 0x49, 0x46},   // 2
  {0x21, 0x41, 0x49, 0x4D, 0x33},   // 3
  {0x18, 0x14, 0x12, 0x7F, 0x10},   // 4
  {0x27, 0x45, 0x45, 0x45, 0x39},   // 5
  {0x3C, 0x4A, 0x49, 0x49, 0x31},   // 6
  {0x41, 0x21, 0x11, 0x09, 0x07},   // 7
  {0x36, 0x49, 0x49, 0x49, 0x36},   // 8
  {0x46, 0x49, 0x49, 0x29, 0x1E},   // 9
  {0x00, 0x00, 0x14, 0x00, 0x00},   // :
  {0x00, 0x40, 0x34, 0x00, 0x00},   // ;
  {0x00, 0x08, 0x14, 0x22, 0x41},   // <
  {0x14, 0x14, 0x14, 0x14, 0x14},   // =
  {0x00, 0x41, 0x22, 0x14, 0x08},   // >
  {0x02, 0x01, 0x59, 0x09, 0x06},   // ?
  {0x3E, 0x41, 0x5D, 0x59, 0x4E},   // @
  {0x7C, 0x12, 0x11, 0x12, 0x7C},   // A
  {0x7F, 0x49, 0x49, 0x49, 0x36},   // B
  {0x3E, 0x41, 0x41, 0x41, 0x22},   // C
  {0x7F, 0x41, 0x41, 0x41, 0x3E},   // D
  {0x7F, 0x49, 0x49, 0x49, 0x41},   // E
  {0x7F, 0x09, 0x09, 0x09, 0x01},   // F
  {0x3E, 0x41, 0x41, 0x51, 0x73},   // G
  {0x7F, 0x08, 0x08, 0x08, 0x7F},   // H
  {0x00, 0x41, 0x7F, 0x41, 0x00},   // I
  {0x20, 0x40, 0x41, 0x3F, 0x01},   // J
  {0x7F, 0x08, 0x14, 0x22, 0x41},   // K
  {0x7F, 0x40, 0x40, 0x40, 0x40},   // L
  {0x7F, 0x02, 0x1C, 0x02, 0x7F},   // M
  {0x7F, 0x04, 0x08, 0x10, 0x7F},   // N
  {0x3E, 0x41, 0x41, 0x41, 0x3E},   // O
  {0x7F, 0x09, 0x09, 0x09, 0x06},   // P
  {0x3E, 0x41, 0x51, 0x21, 0x5E},   // Q
  {0x7F, 0x09, 0x19, 0x29, 0x46},   // R
  {0x26, 0x49, 0x49, 0x49, 0x32},   // S
  {0x03, 0x01, 0x7F, 0x01, 0x03},   // T
  {0x3F, 0x40, 0x40, 0x40, 0x3F},   // U
  {0x1F, 0x20, 0x40, 0x20, 0x1F},   // V
  {0x3F, 0x40, 0x38, 0x40, 0x3F},   // W
  {0x63, 0x14, 0x08, 0x14, 0x63},   // X
  {0x03, 0x04, 0x78, 0x04, 0x03},   // Y
  {0x61, 0x59, 0x49, 0x4D, 0x43},   // Z
  {0x00, 0x7F, 0x41, 0x41, 0x41},   // [
  {0x02, 0x04, 0x08, 0x10, 0x20},   // backslash
  {0x00, 0x41, 0x41, 0x41, 0x7F},   // ]
  {0x04, 0x02, 0x01, 0x02, 0x04},   // ^
  {0x40, 0x40, 0x40, 0x40, 0x40},   // _
  {0x00, 0x03, 0x07, 0x08, 0x00},   // `
  {0x20, 0x54, 0x54, 0x78, 0x40},   // a
  {0x7F, 0x28, 0x44, 0x44, 0x38},   // b
  {0x38, 0x44, 0x44, 0x44, 0x28},   // c
  {0x38, 0x44, 0x44, 0x28, 0x7F},   // d
  {0x38, 0x54, 0x54, 0x54, 0x18},   // e
  {0x00, 0x08, 0x7E, 0x09, 0x02},   // f
  {0x18, 0xA4, 0xA4, 0x9C, 0x78},   // g
  {0x7F, 0x08, 0x04, 0x04, 0x78},   // h
  {0x00, 0x44, 0x7D, 0x40, 0x00},   // i
  {0x20, 0x40, 0x40, 0x3D, 0x00},   // j
  {0x7F, 0x10, 0x28, 0x44, 0x00},   // k
  {0x00, 0x41, 0x7F, 0x40, 0x00},   // l
  {0x7C, 0x04, 0x78, 0x04, 0x78},   // m
  {0x7C, 0x08, 0x04, 0x04, 0x78},   // n
  {0x38, 0x44, 0x44, 0x44, 0x38},   // o
  {0xFC, 0x18, 0x24, 0x24, 0x18},   // p
  {0x18, 0x24, 0x24, 0x18, 0xFC},   // q
  {0x7C, 0x08, 0x04, 0x04, 0x08},   // r
  {0x48, 0x54, 0x54, 0x54, 0x24},   // s
  {0x04, 0x04, 0x3F, 0x44, 0x24},   // t
  {0x3C, 0x40, 0x40, 0x20, 0x7C},   // u
  {0x1C, 0x20, 0x40, 0x20, 0x1C},   // v
  {0x3C, 0x40, 0x30, 0x40, 0x3C},   // w
  {0x44, 0x28, 0x10, 0x28, 0x44},   // x
  {0x4C, 0x90, 0x90, 0x90, 0x7C},   // y
  {0x44, 0x64, 0x54, 0x4C, 0x44},   // z
  {0x00, 0x08, 0x36, 0x41, 0x00},   // {
  {0x00, 0x00, 0x77, 0x00, 0x00},   // |
  {0x00, 0x41, 0x36, 0x08, 0x00},   // }
  {0x02, 0x01, 0x02, 0x04, 0x02},   // ~
};
static const uint16_t SCROLL_STEP_MS = 120;   // one column every 120 ms: a slow roll

static std::vector<uint8_t> scrollBuf;        // the whole text as columns (bit 0 = top row)
static int scrollPos = 0;                     // text column at the display's left edge (starts at -8: off the right)
static uint32_t scrollStepAt = 0;             // when the last column step was drawn
static bool scrolling = false;

// The 5 columns of a character; anything outside printable ASCII shows as '?'.
static void glyphColumns(char c, uint8_t cols[5]) {
  uint8_t i = (c >= 32 && c <= 126) ? c - 32 : '?' - 32;
  for (uint8_t k = 0; k < 5; k++) cols[k] = pgm_read_byte(&FONT5X7[i][k]);
}

// UTF-8 to plain ASCII: accented Latin letters lose the accent (Câmera -> Camera), anything else becomes '?'.
static String asciiOf(const String& s) {
  static const char LATIN1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";   // U+00C0 to U+00FF
  String o;
  o.reserve(s.length());
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t b = s[i];
    if (b < 0x80) { o += (char)b; continue; }
    if ((b == 0xC3) && i + 1 < s.length() && ((uint8_t)s[i + 1] & 0xC0) == 0x80) {
      o += LATIN1[((uint8_t)s[i + 1] & 0x3F)];
      i++;
      continue;
    }
    if ((b & 0xC0) == 0x80) continue;           // the rest of a character already shown as '?'
    o += '?';
  }
  return o;
}

void displayGlyph(char c) {
  uint8_t frame[8] = {0};
  uint8_t cols[5];
  glyphColumns(c, cols);
  for (uint8_t k = 0; k < 5; k++)               // columns 1-5, rows 1-7
    for (uint8_t r = 0; r < 7; r++)
      if (cols[k] & (1 << r)) frame[r + 1] |= 0x40 >> k;
  frame[0] |= 0x01;                             // the top-right LED: the start-up window is open
  displayShow(frame);
}

void displayAll(bool on) {
  uint8_t frame[8];
  memset(frame, on ? 0xFF : 0x00, sizeof(frame));
  displayShow(frame);
}

void displayScroll(const String& text) {
  String t = asciiOf(text);
  scrollBuf.clear();
  scrollBuf.reserve(t.length() * 5);
  for (char c : t) {
    uint8_t cols[5];
    glyphColumns(c, cols);
    int8_t first = 0, last = 4;
    while (first <= 4 && !cols[first]) first++;
    if (first > 4) { scrollBuf.insert(scrollBuf.end(), 3, 0); continue; }   // a space
    while (!cols[last]) last--;
    for (int8_t k = first; k <= last; k++) scrollBuf.push_back(cols[k]);
    scrollBuf.push_back(0);
  }
  scrollPos = -8;
  scrollStepAt = 0;
  scrolling = !scrollBuf.empty();
}

bool displayScrolling() {
  if (!scrolling) return false;
  uint32_t now = millis();
  if (scrollStepAt && now - scrollStepAt < SCROLL_STEP_MS) return true;   // not time for the next column yet
  scrollStepAt = now;
  int offset = scrollPos++;                   // exactly one column per step: never skips, even after a pause
  int total = scrollBuf.size();
  if (offset >= total) {
    scrolling = false;
    std::vector<uint8_t>().swap(scrollBuf);   // give the memory back
    return false;
  }
  uint8_t frame[8] = {0};
  for (uint8_t c = 0; c < 8; c++) {
    int col = offset + c;
    if (col < 0 || col >= total) continue;
    for (uint8_t r = 0; r < 8; r++)
      if (scrollBuf[col] & (1 << r)) frame[r] |= 0x80 >> c;
  }
  displayShow(frame);
  return true;
}
