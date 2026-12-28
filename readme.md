# Thumby in Arduino C++

Sketches for the original Thumby (RP2040, 72×40 display), built with `arduino-cli`.

| Sketch | Function |
|---|---|
| `thumby_keyboard` | Thumby as a USB keyboard (default) |
| `thumby_monitor` | Thumby as a USB monitor and USB keyboard at the same time (Linux) |
| `hello` | Test for display, buttons, sound and serial output |

## Installing without compiling

A ready-made `.uf2` file of `thumby_monitor` is available on the [releases page](https://github.com/1linux/thumby-usb-display/releases).

**Back up your games first:** flashing replaces the original Thumby firmware, and files stored on the device may be lost.

1. Switch the Thumby off, hold the D-pad down and switch it on while it is connected via USB. The drive `RPI-RP2` appears.
2. Copy the `.uf2` file to that drive. The Thumby restarts by itself.
3. After about 10 seconds, it shows up as a second monitor.

## Building and flashing

A fresh clone needs the toolchain first, see [Setting up the toolchain](#setting-up-the-toolchain).

```bash
make                       # builds thumby_keyboard
make flash                 # builds and copies to the Thumby
make flash SKETCH=thumby_monitor    # another sketch
```

Before `make flash`, the Thumby must be in its bootloader: switch it off, hold the D-pad down, switch it on. The drive `RPI-RP2` appears and must be mounted.

If one of these sketches is already running, this also works without pressing any buttons:

```bash
sudo stty -F /dev/ttyACM0 1200
```

The serial output of `hello` is on `/dev/ttyACM0`. To read it, your user must be in the `dialout` group.

## Key mapping (`thumby_keyboard` and `thumby_monitor`)

| Thumby | Key on the host |
|---|---|
| D-pad | Arrow keys |
| A | Space |
| B | Enter |

With `thumby_monitor`, A and B only reach the host when released, because a long press toggles the monitor (see below). Holding a key down only works with the D-pad there.

The mapping is in the `MAP` table, separately in each of the two sketches. For letters on a host with a non-US layout, pass the layout, for example `Keyboard.begin(KeyboardLayout_de_DE)` for German.

## USB monitor (`thumby_monitor`)

The sketch speaks the GUD protocol. Linux detects the Thumby with the kernel driver `gud` as a 72×40 pixel display and converts colors to black and white itself. Tested with kernel 7.0 on Ubuntu.

GNOME adds the Thumby as a second monitor about 10 seconds after it is plugged in. Its position can be changed under *Settings → Displays*. The mouse pointer can only cross over where the two monitors touch.

```bash
thumby_monitor/thumby_show.py text "Hello\nWorld"
thumby_monitor/thumby_show.py clock
thumby_monitor/thumby_show.py image picture.png
thumby_monitor/thumby_show.py demo      # test pattern
```

The script needs Pillow and finds the Thumby by itself. On a desktop, it opens a fullscreen window there (using PyGObject and GTK 3) and runs until stopped with Ctrl+C.

Without a desktop, for example on a text console, it writes to the framebuffer (`/dev/fbN`). This requires `sudo` or membership in the `video` group. Your own programs can write 72×40 pixels there with 4 bytes per pixel (B, G, R, unused), 11520 bytes in total.

To disconnect the monitor without unplugging it, hold A or B for 3 seconds. "OK to unplug" appears once the host has released it (up to about 15 seconds, as Linux only polls the status every 10 seconds). Holding for another 3 seconds reconnects it.

**Unplugging:** Disconnecting the monitor this way first is the safest option. With firmware before 0.5, GNOME Shell could crash when the Thumby was plugged in again, and open programs were lost (`Failed to hotplug secondary gpu … device already present`, observed with Mutter 50.1). Since 0.5, the Thumby reports its monitor as disconnected for the first seconds after being plugged in (2 seconds in 0.5, 5 seconds since 0.6). The crash has not occurred since, but the underlying bug is in GNOME.

While the host is not sending an image, the Thumby shows "No signal" and the firmware version. After plugging it in, "Connecting..." appears for up to about 10 seconds until the first image arrives.

The firmware version is set in `thumby_monitor.ino` (`FIRMWARE_VERSION`). It is also part of the USB product name, so the host can read it:

```bash
lsusb -v -d 1d50:614d 2>/dev/null | grep iProduct
```

Windows does not include a driver for GUD displays, so the monitor needs a separate driver there.

## Patched Thumby library

**Do not replace `libraries/Thumby` with the original**, otherwise the display does not work with the current core. Tested with arduino-pico 6.5.0.

The original relies on the SPI defaults. The current core starts with 0 Hz and LSBFIRST and does not call `spi_init()`. Changes in `libraries/Thumby/src/Thumby.cpp`:

- SPI explicitly set to 4 MHz, MSBFIRST, mode 0
- no MISO, because the default pin GPIO16 is the display's chip select on the Thumby
- delays before and after the display reset
- an empty frame is sent before the display is switched on

Known limitation: `thumby.play()` plays tones below about 2–3 kHz incorrectly, because the 16-bit PWM counter overflows.

## Setting up the toolchain

`tools/` is not in the repo and must be set up once after a fresh clone (Linux x86_64, about 2 GB). Run all commands in the project folder.

1. Download `arduino-cli` 1.6.1, verify it and extract it to `tools/bin/`:

   ```bash
   mkdir -p tools/bin
   cd tools
   curl -fLO https://github.com/arduino/arduino-cli/releases/download/v1.6.1/arduino-cli_1.6.1_Linux_64bit.tar.gz
   curl -fLO https://github.com/arduino/arduino-cli/releases/download/v1.6.1/1.6.1-checksums.txt
   sha256sum -c --ignore-missing 1.6.1-checksums.txt
   tar xzf arduino-cli_1.6.1_Linux_64bit.tar.gz -C bin arduino-cli
   cd ..
   ```

   `sha256sum` must report `OK`.

2. In `arduino-cli.yaml`, change the absolute paths under `directories` to your own project folder. This is also necessary after moving the folder.

3. Install the core `rp2040:rp2040` 6.5.0:

   ```bash
   tools/bin/arduino-cli --config-file arduino-cli.yaml core update-index
   tools/bin/arduino-cli --config-file arduino-cli.yaml core install rp2040:rp2040@6.5.0
   ```

After that, `make` builds the sketch. Packages for other systems are available on the [release page](https://github.com/arduino/arduino-cli/releases/tag/v1.6.1).

## License

The project's own code is released under the [MIT License](LICENSE). The bundled third-party parts have their own terms:

- **`libraries/Thumby`** by TinyCircuits, modified as described above: [CC BY-SA 3.0](libraries/Thumby/LICENSE.txt)
- **`libraries/GraphicsBuffer`** by TinyCircuits, reduced to the one font used here: [LGPL](libraries/GraphicsBuffer/License.txt)
- **The font Thin Pixel-7** (in `libraries/GraphicsBuffer/src/font.h`) by Sizenko Alexander, [Style-7](http://www.styleseven.com): free for use in freeware with credit, [commercial use requires a license](libraries/GraphicsBuffer/thinPixel7License.txt). Replace the font before selling anything based on this firmware.

## Links

- GUD protocol: https://github.com/torvalds/linux/blob/master/include/drm/gud.h
- TinyCircuits guide: https://thumby.us/CCPP/Environment-Setup/
- Arduino core: https://github.com/earlephilhower/arduino-pico
- Thumby library (original): https://github.com/TinyCircuits/TinyCircuits-Thumby-Lib
- GraphicsBuffer library: https://github.com/TinyCircuits/TinyCircuits-GraphicsBuffer-Lib
