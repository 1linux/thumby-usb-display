// Thumby as a USB keyboard (HID).
// Keyboard.begin() re-enumerates the Thumby on USB, after which the host sees
// it as a keyboard. The serial port remains available as well.
#include <Thumby.h>
#include <Keyboard.h>
#include <tusb.h>

Thumby thumby;

struct Mapping {
  uint8_t button;     // mask from Thumby.h
  uint8_t key;        // key sent to the host
  const char* label;  // text shown on the display
  int x, y;
};

// Change the mapping here. Special keys (KEY_...) are listed in HID_Keyboard.h.
// Letters depend on the layout, e.g. Keyboard.begin(KeyboardLayout_de_DE).
const Mapping MAP[] = {
  { BUTTON_U, KEY_UP_ARROW,    "U",     12, 11 },
  { BUTTON_L, KEY_LEFT_ARROW,  "L",      2, 20 },
  { BUTTON_R, KEY_RIGHT_ARROW, "R",     22, 20 },
  { BUTTON_D, KEY_DOWN_ARROW,  "D",     12, 29 },
  { BUTTON_A, ' ',             "Space", 40, 14 },
  { BUTTON_B, KEY_RETURN,      "Enter", 40, 26 },
};

uint8_t readButtons() {
  uint8_t state = 0;
  for (const Mapping& m : MAP) {
    if (thumby.isPressed(m.button)) state |= m.button;
  }
  return state;
}

void draw(uint8_t state, bool connected) {
  thumby.clear();
  thumby.setCursor(0, 0);
  thumby.print(connected ? "USB Keyboard" : "No USB");
  for (const Mapping& m : MAP) {
    if (state & m.button) {  // show pressed buttons only
      thumby.setCursor(m.x, m.y);
      thumby.print(m.label);
    }
  }
  thumby.writeBuffer(thumby.getBuffer(), thumby.getBufferSize());
}

void setup() {
  thumby.begin();
  Keyboard.begin();
}

void loop() {
  static uint8_t lastRaw = 0;  // previous sample (debouncing)
  static uint8_t sent = 0;     // state known to the host
  static bool wasConnected = false;

  bool connected = tud_ready();
  if (connected && !wasConnected) {  // newly connected: no key may stay stuck
    Keyboard.releaseAll();
    sent = 0;
  }
  wasConnected = connected;

  uint8_t raw = readButtons();
  // Only accept a state once two samples agree
  if (connected && raw == lastRaw && raw != sent) {
    for (const Mapping& m : MAP) {
      if ((raw ^ sent) & m.button) {
        if (raw & m.button) Keyboard.press(m.key);
        else Keyboard.release(m.key);
      }
    }
    sent = raw;
  }
  lastRaw = raw;

  draw(raw, connected);
  delay(5);
}
