// USB display using the GUD protocol (Linux driver "gud").
// Protocol: include/drm/gud.h in the Linux kernel.
#pragma once
#include <stdint.h>

namespace gud {

constexpr int WIDTH = 72;
constexpr int HEIGHT = 40;
constexpr int FB_SIZE = WIDTH * HEIGHT / 8;

// Registers the display on USB under this product name. Call from setup().
// The string must stay valid.
void begin(const char* productName);

// true while the host is using the display and has it switched on
bool active();

// Reports the monitor to the host as connected or disconnected, like pulling
// a monitor cable. The USB device itself stays connected.
void setPlugged(bool on);
bool isPlugged();

// true from the host's first contact until it switches the display on.
// Gives up after 30 seconds.
bool connecting();

// After setPlugged(false): true once the host has released the display
bool released();

// Copies the frame (SSD1306 format) to dst if it has changed since the last
// call or if force is set. Otherwise returns false.
bool takeFrame(uint8_t* dst, bool force);

}  // namespace gud
