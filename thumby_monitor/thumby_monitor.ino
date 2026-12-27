// Thumby as a USB monitor (72x40, black and white) and USB keyboard at once.
// Linux detects the display with the kernel driver "gud", the buttons show up
// as a regular HID keyboard. Holding A or B for 3 seconds disconnects the
// monitor from the host or reconnects it. Do this before unplugging (see readme).
#include <Thumby.h>
#include <Keyboard.h>
#include <tusb.h>
#include "gud_display.h"

// Shown below "No signal" and part of the USB product name
#define FIRMWARE_VERSION "0.5"

Thumby thumby;

struct Mapping {
  uint8_t button;  // mask from Thumby.h
  uint8_t key;     // key sent to the host
};

// A and B are sent on release, so that a long press does not type anything
const uint8_t HOLD_BUTTONS = BUTTON_A | BUTTON_B;
const uint32_t HOLD_MS = 3000;
const uint32_t TAP_MS = 30;  // how long the host sees the key as pressed

// Same mapping as in thumby_keyboard
const Mapping MAP[] = {
  { BUTTON_U, KEY_UP_ARROW },
  { BUTTON_L, KEY_LEFT_ARROW },
  { BUTTON_R, KEY_RIGHT_ARROW },
  { BUTTON_D, KEY_DOWN_ARROW },
  { BUTTON_A, ' ' },
  { BUTTON_B, KEY_RETURN },
};

void show() {
  thumby.writeBuffer(thumby.getBuffer(), thumby.getBufferSize());
}

void showText(const char* line1, const char* line2) {
  thumby.clear();
  thumby.setCursor(0, line2 ? 8 : 14);
  thumby.print(line1);
  if (line2) {
    thumby.setCursor(0, 22);
    thumby.print(line2);
  }
  show();
}

void updateDisplay() {
  enum View { NONE, FRAME, NO_SIGNAL, CONNECTING, UNPLUGGING, UNPLUGGED };
  static View shown = NONE;

  View view;
  if (!gud::isPlugged()) {
    // Once released, it stays released
    view = shown == UNPLUGGED || gud::released() ? UNPLUGGED : UNPLUGGING;
  } else {
    view = gud::active() ? FRAME : gud::connecting() ? CONNECTING : NO_SIGNAL;
  }
  const bool changed = view != shown;
  shown = view;

  if (view == FRAME) {
    // When switching views, also show a frame that was received earlier
    if (gud::takeFrame(thumby.getBuffer(), changed)) show();
  } else if (changed) {
    if (view == NO_SIGNAL) showText("No signal", "v" FIRMWARE_VERSION);
    else if (view == CONNECTING) showText("Connecting...", nullptr);
    else if (view == UNPLUGGING) showText("Detaching...", nullptr);
    else showText("Display off", "OK to unplug");
  }
}

// Turns the button state into the keys the host should see
uint8_t handleHold(uint8_t pressed) {
  static uint8_t before = 0;
  static uint32_t holdStart = 0;
  static bool toggled = false;  // this press has already toggled
  static uint8_t tap = 0;
  static uint32_t tapStart = 0;

  const uint8_t held = pressed & HOLD_BUTTONS;
  const uint8_t releasedNow = before & ~held;
  if (held & ~before) holdStart = millis();
  before = held;

  if (held && !toggled && millis() - holdStart >= HOLD_MS) {
    toggled = true;
    gud::setPlugged(!gud::isPlugged());
  }
  if (tap && millis() - tapStart >= TAP_MS) tap = 0;
  if (releasedNow && !toggled) {
    tap |= releasedNow;
    tapStart = millis();
  }
  if (!held) toggled = false;
  return (pressed & ~HOLD_BUTTONS) | tap;
}

void updateKeys() {
  static uint32_t lastSample = 0;
  static uint8_t lastRaw = 0;  // previous sample (debouncing)
  static uint8_t pressed = 0;  // debounced state
  static uint8_t sent = 0;     // state known to the host
  static bool wasConnected = false;

  if (millis() - lastSample < 5) return;
  lastSample = millis();

  const bool connected = tud_ready();
  if (connected && !wasConnected) {  // newly connected: no key may stay stuck
    Keyboard.releaseAll();
    sent = 0;
  }
  wasConnected = connected;

  uint8_t raw = 0;
  for (const Mapping& m : MAP) {
    if (thumby.isPressed(m.button)) raw |= m.button;
  }
  // Only accept a state once two samples agree
  if (raw == lastRaw) pressed = raw;
  lastRaw = raw;

  const uint8_t keys = handleHold(pressed);
  if (!connected || keys == sent) return;
  for (const Mapping& m : MAP) {
    if ((keys ^ sent) & m.button) {
      if (keys & m.button) Keyboard.press(m.key);
      else Keyboard.release(m.key);
    }
  }
  sent = keys;
}

void setup() {
  thumby.begin();
  Keyboard.begin();
  gud::begin("Thumby Monitor " FIRMWARE_VERSION);  // last: enumerates the Thumby with both functions
}

void loop() {
  updateKeys();
  updateDisplay();
  delay(1);
}
