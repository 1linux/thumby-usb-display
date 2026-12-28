Turns your Thumby into a 72×40 USB display and keyboard. No compiling needed.

New in 0.6: after being plugged in, the Thumby reports its monitor as disconnected for 5 instead of 2 seconds. GNOME could miss the monitor when it was busy.

## Installation

**Back up your games first:** flashing replaces the original Thumby firmware, and files stored on the device may be lost.

1. Switch the Thumby off, hold the D-pad down and switch it on while connected via USB. A drive named `RPI-RP2` appears.
2. Copy `@FILE@` to that drive. The Thumby restarts by itself.
3. After about 10 seconds it shows up as a second monitor.

Linux includes the driver. For Windows, install [gud-windows-driver](https://github.com/1linux/gud-windows-driver).

Hold A or B for 3 seconds to disconnect the monitor without unplugging.

## Licenses

The project's own code is MIT licensed. The binary also contains the Thumby library by TinyCircuits (CC BY-SA 3.0, modified), GraphicsBuffer by TinyCircuits (LGPL 3), the arduino-pico core (LGPL 2.1) and the font Thin Pixel-7 by Sizenko Alexander, Style-7 (http://www.styleseven.com, free for use in freeware). The source code and build instructions are in this repository.
