#!/usr/bin/env python3
"""Shows text, a clock, images or a test pattern on the Thumby monitor.

  thumby_show.py text "Hello World"
  thumby_show.py clock
  thumby_show.py image picture.png
  thumby_show.py demo

If the Thumby is part of the desktop (e.g. GNOME), the script opens a
fullscreen window there and runs until Ctrl+C. Otherwise it writes to the
framebuffer of the kernel driver gud. This requires write access to /dev/fbN
(group video or sudo).
"""
import argparse
import signal
import sys
import time
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont, ImageOps

SIZE = (72, 40)


def find_framebuffer():
    for fb in sorted(Path("/sys/class/graphics").glob("fb[0-9]*")):
        if (fb / "name").read_text().strip() == "guddrmfb":
            size = (fb / "virtual_size").read_text().strip()
            bpp = (fb / "bits_per_pixel").read_text().strip()
            stride = int((fb / "stride").read_text())
            if size != "72,40" or bpp != "32" or stride != 288:
                sys.exit(f"Unexpected format: {size}, {bpp} bpp, stride {stride}")
            return f"/dev/{fb.name}"
    sys.exit("No Thumby monitor found")


def show(fb, img):
    data = img.convert("RGBX").tobytes("raw", "BGRX")
    with open(fb, "wb", buffering=0) as f:
        f.write(data)


def draw_text(text, size):
    img = Image.new("1", SIZE)
    draw = ImageDraw.Draw(img)
    draw.fontmode = "1"  # no antialiasing
    font = ImageFont.load_default(size)
    pos = (SIZE[0] // 2, SIZE[1] // 2)
    draw.multiline_text(pos, text, fill=1, font=font, anchor="mm", align="center")
    return img


def draw_clock():
    return draw_text(time.strftime("%H:%M:%S\n%d.%m.%Y"), 12)


def draw_demo():
    img = draw_text("Hello!\n", 14)
    draw = ImageDraw.Draw(img)
    draw.rectangle((0, 0, SIZE[0] - 1, SIZE[1] - 1), outline=1)
    way = SIZE[0] - 14
    pos = int(time.time() * 15) % (2 * way)
    x = 4 + min(pos, 2 * way - pos)  # back and forth
    draw.rectangle((x, 28, x + 5, 33), fill=1)
    return img


def load_image(file):
    with Image.open(file) as img:
        gray = ImageOps.exif_transpose(img).convert("L")
    return ImageOps.pad(gray, SIZE).convert("1")  # with dithering


def show_in_window(frame, delay):
    """Fullscreen window on the Thumby. False if it is not part of the desktop."""
    try:
        import gi
        gi.require_version("Gdk", "3.0")
        gi.require_version("Gtk", "3.0")
        from gi.repository import Gdk, GdkPixbuf, GLib, Gtk
    except (ImportError, ValueError):
        return False
    display = Gdk.Display.get_default()
    if display is None:
        return False
    for number in range(display.get_n_monitors()):
        monitor = display.get_monitor(number)
        geo, scale = monitor.get_geometry(), monitor.get_scale_factor()
        if (geo.width * scale, geo.height * scale) == SIZE:
            break
    else:
        return False

    window = Gtk.Window(title="Thumby")
    window.set_decorated(False)
    window.set_default_size(*SIZE)
    picture = Gtk.Image()
    window.add(picture)

    def update():
        data = GLib.Bytes.new(frame().convert("RGB").tobytes())
        picture.set_from_pixbuf(GdkPixbuf.Pixbuf.new_from_bytes(
            data, GdkPixbuf.Colorspace.RGB, False, 8, *SIZE, SIZE[0] * 3))
        if delay:
            GLib.timeout_add(max(1, int(delay() * 1000)), update)
        return False

    def on_removed(_, removed):
        if removed == monitor:  # otherwise the window would jump to the main monitor
            Gtk.main_quit()

    display.connect("monitor-removed", on_removed)
    window.connect("destroy", Gtk.main_quit)
    for sig in (signal.SIGINT, signal.SIGTERM):
        signal.signal(sig, lambda *_: Gtk.main_quit())
    # Python only handles signals if Python code runs regularly
    GLib.timeout_add(200, lambda: True)
    update()
    window.fullscreen_on_monitor(display.get_default_screen(), number)
    window.show_all()
    Gtk.main()
    return True


def show_in_framebuffer(frame, delay):
    fb = find_framebuffer()
    try:
        show(fb, frame())
        while delay:
            time.sleep(delay())
            show(fb, frame())
    except PermissionError:
        sys.exit(f"The Thumby is not part of the desktop, and {fb} is not writable.\n"
                 "GNOME: wait about 10 seconds after plugging in, then try again.\n"
                 "Without a desktop: requires group video or sudo.")
    except KeyboardInterrupt:
        pass


def main():
    p = argparse.ArgumentParser(description="Output on the Thumby monitor")
    sub = p.add_subparsers(dest="cmd", required=True)
    t = sub.add_parser("text", help="show text")
    t.add_argument("text")
    t.add_argument("--size", type=int, default=12, help="font size in pixels")
    sub.add_parser("clock", help="clock, stop with Ctrl+C")
    i = sub.add_parser("image", help="show an image file")
    i.add_argument("file")
    sub.add_parser("demo", help="test pattern with a moving square, stop with Ctrl+C")
    args = p.parse_args()

    delay = None  # seconds until the next frame, None: still image
    if args.cmd == "text":
        img = draw_text(args.text.replace("\\n", "\n"), args.size)
        frame = lambda: img
    elif args.cmd == "image":
        img = load_image(args.file)
        frame = lambda: img
    elif args.cmd == "clock":
        frame = draw_clock
        delay = lambda: 1.01 - time.time() % 1  # just after the second changes
    else:
        frame = draw_demo
        delay = lambda: 0.1

    if not show_in_window(frame, delay):
        show_in_framebuffer(frame, delay)


if __name__ == "__main__":
    main()
