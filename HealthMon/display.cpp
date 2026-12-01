// MAX7219 8x8 red LED matrix, driven by bit-banging (no library).
#include "app.h"

// ---------------------------------------------------------------- wiring (cfg.wiring, set by displayInit)
// Soldered D1 mini: its D2, D3, D4, G and 5V pins line up with the module's CLK, CS, DIN, GND and VCC.
// D3 (GPIO0) and D4 (GPIO2) must be high at power-up; the D1 mini's pull-ups keep them so, as the MAX7219's inputs
// don't pull. D4 also drives the D1 mini's blue LED (lit when low), so DIN rests high between transfers.
static uint8_t PIN_DIN = D4;
static uint8_t PIN_CLK = D2;
static uint8_t PIN_CS  = D3;
static bool dinRestsHigh = true;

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
static uint8_t lastFrame[8];                  // the last frame asked for, before rotation (redrawn on a rotation change)
static uint8_t quarterTurns = 0;              // image rotation: 0, 1 = 90 clockwise, 2 = 180, 3 = 90 counter-clockwise

int16_t rotationDegrees(long degrees) {
  long q = ((degrees % 360) + 360 + 45) % 360 / 90;   // nearest quarter turn, clockwise
  return q == 3 ? -90 : (int16_t)(q * 90);
}

void displaySetRotation(int16_t degrees) {
  int16_t d = rotationDegrees(degrees);
  quarterTurns = d == -90 ? 3 : d / 90;
  shownValid = false;
  displayShow(lastFrame);
}

// Bits go out at about 250 kHz, well under the MAX7219's 10 MHz: the module runs on 5 V and reads the ESP8266's 3.3 V
// as high only just, so slow, settled edges are safer, above all over wires.
static void shiftByte(uint8_t b) {
  for (int8_t i = 7; i >= 0; i--) {
    digitalWrite(PIN_DIN, (b >> i) & 1);
    delayMicroseconds(1);
    digitalWrite(PIN_CLK, HIGH);
    delayMicroseconds(1);
    digitalWrite(PIN_CLK, LOW);
  }
}

static void mxSend(uint8_t reg, uint8_t data) {
  digitalWrite(PIN_CS, LOW);
  delayMicroseconds(1);
  shiftByte(reg);
  shiftByte(data);
  delayMicroseconds(1);
  digitalWrite(PIN_CS, HIGH);                 // the MAX7219 takes the 16 bits on this rising edge
  if (dinRestsHigh) digitalWrite(PIN_DIN, HIGH);
}

static uint8_t brightnessNow = 4;
static uint32_t configSentAt = 0;

// The chip's set-up. It's sent again every few seconds (displayShow), so a module that missed it, or lost it to a
// power dip, comes back by itself.
static void mxConfig() {
  mxSend(0x0F, 0x00);           // display test off
  mxSend(0x09, 0x00);           // no BCD decode: raw LEDs
  mxSend(0x0B, 0x07);           // scan all 8 rows
  mxSend(0x0A, brightnessNow & 0x0F);
  mxSend(0x0C, 0x01);           // normal operation (not shut down)
  configSentAt = millis();
}

void displayInit(uint8_t brightness, uint8_t wiring) {
  if (wiring == WIRING_WIRED) { PIN_DIN = D7; PIN_CLK = D5; PIN_CS = D6; dinRestsHigh = false; }
  else                        { PIN_DIN = D4; PIN_CLK = D2; PIN_CS = D3; dinRestsHigh = true; }
  digitalWrite(PIN_CS, HIGH);
  digitalWrite(PIN_CLK, LOW);
  digitalWrite(PIN_DIN, dinRestsHigh ? HIGH : LOW);
  pinMode(PIN_DIN, OUTPUT);
  pinMode(PIN_CLK, OUTPUT);
  pinMode(PIN_CS, OUTPUT);
  brightnessNow = brightness;
  mxConfig();
  for (uint8_t r = 1; r <= 8; r++) mxSend(r, 0x00);
  shownValid = false;
}

void displaySetBrightness(uint8_t brightness) {
  brightnessNow = brightness;
  mxSend(0x0A, brightness & 0x0F);
}

// Lights the matrix in four steps, printing each on the serial port. Takes about 8 s, then shows what it showed before.
void displayTest() {
  Serial.println(F("\n[display] test 1/4: all LEDs at full brightness (the chip's own test mode), 3 s"));
  mxSend(0x0F, 0x01);
  delay(3000);
  mxSend(0x0F, 0x00);
  mxConfig();
  Serial.println(F("[display] test 2/4: each row, top to bottom"));
  for (uint8_t r = 0; r < 8; r++) {
    for (uint8_t i = 0; i < 8; i++) mxSend(i + 1, i == r ? 0xFF : 0x00);
    delay(200);
  }
  Serial.println(F("[display] test 3/4: each column, left to right"));
  for (uint8_t c = 0; c < 8; c++) {
    for (uint8_t i = 0; i < 8; i++) mxSend(i + 1, 0x80 >> c);
    delay(200);
  }
  Serial.printf("[display] test 4/4: all LEDs at the set brightness (%u of 15), 2 s\n", brightnessNow);
  for (uint8_t i = 0; i < 8; i++) mxSend(i + 1, 0xFF);
  delay(2000);
  Serial.println(F("[display] test done"));
  mxConfig();
  shownValid = false;
  displayShow(lastFrame);
}

void displayShow(const uint8_t frame[8]) {
  if (frame != lastFrame) memcpy(lastFrame, frame, 8);
  uint8_t out[8];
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
  if (millis() - configSentAt > 5000) {        // re-send the set-up and every row now and then
    mxConfig();
    shownValid = false;
  }
  for (uint8_t r = 0; r < 8; r++) {
    if (!shownValid || out[r] != shown[r]) {
      mxSend(r + 1, out[r]);
      shown[r] = out[r];
    }
  }
  shownValid = true;
}

// ---------------------------------------------------------------- scrolling text (the IP address)
// 5x7 digits (rows top to bottom, 5 bits each, bit 4 = left) and a 1-column dot. Text sits on rows 0-6.
struct Glyph { char c; uint8_t w; uint8_t rows[7]; };
static const Glyph FONT[] = {
  {'0', 5, {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}},
  {'1', 5, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
  {'2', 5, {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}},
  {'3', 5, {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}},
  {'4', 5, {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},
  {'5', 5, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
  {'6', 5, {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}},
  {'7', 5, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
  {'8', 5, {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}},
  {'9', 5, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
  {'.', 1, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01}},
  {'-', 5, {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
  {' ', 3, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
};
static const uint16_t SCROLL_STEP_MS = 120;   // one column every 120 ms: a slow roll

static String scrollText;
static int scrollCols = 0;
static int scrollPos = 0;                     // text column at the display's left edge (starts at -8: off the right)
static uint32_t scrollStepAt = 0;             // when the last column step was drawn
static bool scrolling = false;

static const Glyph* glyphFor(char c) {
  for (const Glyph& g : FONT) if (g.c == c) return &g;
  return nullptr;
}

void displayGlyph(char c) {
  uint8_t frame[8] = {0};
  const Glyph* g = glyphFor(c);
  if (g && g->w == 5)
    for (uint8_t r = 0; r < 7; r++) frame[r + 1] = g->rows[r] << 2;   // rows 1-7, columns 1-5
  frame[0] |= 0x01;                             // the top-right LED: the start-up window is open
  displayShow(frame);
}

void displayAll(bool on) {
  uint8_t frame[8];
  memset(frame, on ? 0xFF : 0x00, sizeof(frame));
  displayShow(frame);
}

// Is column `col` (0 = left edge of the text), row `row` of the text lit?
static bool textPixel(int col, uint8_t row) {
  for (char c : scrollText) {
    const Glyph* g = glyphFor(c);
    if (!g) continue;
    if (col < g->w) return (g->rows[row] >> (g->w - 1 - col)) & 1;
    col -= g->w + 1;                            // one blank column between characters
    if (col < 0) return false;
  }
  return false;
}

void displayScroll(const String& text) {
  scrollText = text;
  scrollCols = 0;
  for (char c : text) if (const Glyph* g = glyphFor(c)) scrollCols += g->w + 1;
  scrollPos = -8;
  scrollStepAt = 0;
  scrolling = scrollCols > 0;
}

bool displayScrolling() {
  if (!scrolling) return false;
  uint32_t now = millis();
  if (scrollStepAt && now - scrollStepAt < SCROLL_STEP_MS) return true;   // not time for the next column yet
  scrollStepAt = now;
  int offset = scrollPos++;                   // exactly one column per step: never skips, even after a pause
  if (offset >= scrollCols) { scrolling = false; return false; }
  uint8_t frame[8] = {0};
  for (uint8_t c = 0; c < 8; c++) {
    int col = offset + c;
    if (col < 0 || col >= scrollCols) continue;
    for (uint8_t r = 0; r < 7; r++)
      if (textPixel(col, r)) frame[r] |= 0x80 >> c;
  }
  displayShow(frame);
  return true;
}
