// MAX7219 8x8 red LED matrix, driven by bit-banging (no library).
#include "app.h"

// ---------------------------------------------------------------- wiring (NodeMCU pin labels)
static const uint8_t PIN_DIN = D7;
static const uint8_t PIN_CLK = D5;
static const uint8_t PIN_CS  = D6;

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

static uint8_t shown[8];
static bool shownValid = false;

static void mxSend(uint8_t reg, uint8_t data) {
  digitalWrite(PIN_CS, LOW);
  shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, reg);
  shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, data);
  digitalWrite(PIN_CS, HIGH);
}

void displayInit(uint8_t brightness) {
  pinMode(PIN_DIN, OUTPUT);
  pinMode(PIN_CLK, OUTPUT);
  pinMode(PIN_CS, OUTPUT);
  digitalWrite(PIN_CS, HIGH);
  mxSend(0x0F, 0x00);           // display test off
  mxSend(0x09, 0x00);           // no BCD decode: raw LEDs
  mxSend(0x0B, 0x07);           // scan all 8 rows
  displaySetBrightness(brightness);
  mxSend(0x0C, 0x01);           // normal operation
  for (uint8_t r = 1; r <= 8; r++) mxSend(r, 0x00);
  shownValid = false;
}

void displaySetBrightness(uint8_t brightness) {
  mxSend(0x0A, brightness & 0x0F);
}

void displayShow(const uint8_t frame[8]) {
  uint8_t out[8];
  for (uint8_t pr = 0; pr < 8; pr++) {
    uint8_t bits = 0;
    for (uint8_t pc = 0; pc < 8; pc++) {
      uint8_t r = pr, c = pc;
      if (TRANSPOSE) { uint8_t t = r; r = c; c = t; }
      if (FLIP_X) c = 7 - c;
      if (FLIP_Y) r = 7 - r;
      if (frame[r] & (0x80 >> c)) bits |= (0x80 >> pc);
    }
    out[pr] = bits;
  }
  for (uint8_t r = 0; r < 8; r++) {
    if (!shownValid || out[r] != shown[r]) {
      mxSend(r + 1, out[r]);
      shown[r] = out[r];
    }
  }
  shownValid = true;
}
