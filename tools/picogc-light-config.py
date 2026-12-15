#!/usr/bin/env python3
"""Read and change the lighting settings of a Pico Game Controller over USB.

Talks the small configuration protocol in src/settings/settings.h - the
joystick, keyboard and LED reports used by arcade simulators are untouched.

  ./picogc-light-config.py get
  ./picogc-light-config.py set strip-brightness=120 spin-pixel-fade-out-ms=250
  ./picogc-light-config.py set colour-mode=gradient colour-head=ffc800 colour-tail=0064ff --save
  ./picogc-light-config.py set palette=ff6600,00ff88,3366ff --save
  ./picogc-light-config.py defaults --save

Needs python-hidapi:  pip install hidapi
"""

import argparse
import glob
import json
import os
import struct
import sys
import time

try:
    import hid
except ImportError:
    sys.exit("this tool needs python-hidapi:  pip install hidapi")

VID, PID = 0x1CCF, 0x8048
REPORT_ID = 5
CMD_GET, CMD_SET, CMD_SAVE, CMD_DEFAULTS, CMD_INFO = 1, 2, 3, 4, 5
REPLY, SYNC, LAYOUT_VERSION = 0x81, 0x4C, 2
STATUS = {0: "ok", 1: "report too short", 2: "settings layout version mismatch",
          3: "settings length mismatch"}

# Must match settings_t in src/settings/settings.h exactly.
SETTINGS = struct.Struct("<3I10H10B15B")
assert SETTINGS.size == 57, "the packed settings size changed"
FIELDS = [
    ("colour-solid", "colour_solid", "hex"),
    ("colour-head", "colour_head", "hex"),
    ("colour-tail", "colour_tail", "hex"),
    ("led-fade-in-ms", "led_fade_in_ms", "int"),
    ("led-fade-out-ms", "led_fade_out_ms", "int"),
    ("spin-fade-in-ms", "spin_fade_in_ms", "int"),
    ("spin-fade-out-ms", "spin_fade_out_ms", "int"),
    ("spin-pixel-fade-in-ms", "spin_pixel_fade_in_ms", "int"),
    ("spin-pixel-fade-out-ms", "spin_pixel_fade_out_ms", "int"),
    ("spin-speed-smooth-ms", "spin_speed_smooth_ms", "int"),
    ("spin-dir-switch-ms", "spin_dir_switch_ms", "int"),
    ("spin-min-rps", "spin_min_rps_x100", "rps"),
    ("spin-full-rps", "spin_full_rps_x100", "rps"),
    ("led-brightness", "led_brightness", "int"),
    ("strip-brightness", "strip_brightness", "int"),
    ("render-mode", "spin_render_mode", "render"),
    ("colour-mode", "spin_colour_mode", "colours"),
    ("spin-head-size", "spin_head_size_x10", "leds"),
    ("spin-tail-min", "spin_tail_min", "int"),
    ("spin-tail-max", "spin_tail_max", "int"),
    ("spin-reverse-deg", "spin_reverse_deg", "int"),
    ("rgb-mode", "rgb_mode", "rgbmode"),
    ("palette-size", "palette_size", "int"),
]
RENDER_MODES = ["painted trail", "profile tail"]
COLOUR_MODES = ["hue follows the knob", "single colour", "gradient", "palette ramp"]
RGB_MODES = {"cycle": 0, "turbo": 1, "spin": 2}
RGB_MODE_NAMES = ["colour cycle", "turbocharger", "turntable spin"]


def decode(raw):
    values = dict(zip([name for _, name, _ in FIELDS], SETTINGS.unpack(raw)))
    palette_at = SETTINGS.size - 15  # the palette is the last 15 bytes
    values["palette"] = [tuple(raw[palette_at + 3 * i:palette_at + 3 * i + 3])
                         for i in range(5)]
    return values


def encode(values):
    parts = [values[name] for _, name, _ in FIELDS]
    for colour in values["palette"]:
        parts.extend(colour)
    return SETTINGS.pack(*parts)


def show(values):
    for cli, name, kind in FIELDS:
        value = values[name]
        if kind == "hex":
            text = "0x%06X" % value
        elif kind == "rps":
            text = "%.2f rev/s" % (value / 100.0)
        elif kind == "leds":
            text = "%.1f LEDs" % (value / 10.0)
        elif kind == "render":
            text = "%d (%s)" % (value, RENDER_MODES[value] if value < 2 else "?")
        elif kind == "colours":
            text = "%d (%s)" % (value, COLOUR_MODES[value] if value < 4 else "?")
        elif kind == "rgbmode":
            text = "%d (%s)" % (value, RGB_MODE_NAMES[value] if value < 3 else "?")
        else:
            text = str(value)
        print("  %-24s %s" % (cli, text))
    for i in range(values["palette_size"]):
        print("  %-24s 0x%02X%02X%02X" % ("palette[%d]" % i, *values["palette"][i]))


def parse_value(kind, text):
    if kind == "hex":
        return int(text.replace("#", "").replace("0x", ""), 16)
    if kind == "rps":
        return int(round(float(text) * 100))
    if kind == "leds":
        return int(round(float(text) * 10))
    if kind == "rgbmode":
        return RGB_MODES[text.lower()] if text.lower() in RGB_MODES else int(text)
    if kind in ("render", "colours"):
        return int(text)
    return int(text)


def find_device(vid, pid):
    """Open the controller, or explain the two ways this can go wrong."""
    dev = hid.device()
    try:
        dev.open(vid, pid)
    except OSError:
        # The hidapi wheels on PyPI are built on libusb, which talks to the USB
        # device node instead of /dev/hidraw, so a hidraw udev rule does not help.
        wheel = glob.glob(os.path.join(os.path.dirname(getattr(hid, "__file__", "")),
                                       "hidapi.libs", "libusb-*"))
        hint = ("this hidapi build uses libusb, so it also needs permission on "
                "/dev/bus/usb - see tools/99-pico-iidx-controller.rules"
                if wheel else "check the permissions of /dev/hidraw*")
        sys.exit("could not open %04x:%04x (%s)" % (vid, pid, hint))

    # Ask for a read that gives up by itself. The names differ between hidapi
    # versions, and some builds only offer non-blocking mode, in which case the
    # caller has to wait between reads.
    for name in ("set_read_timeout", "read_timeout_ms"):
        setter = getattr(dev, name, None)
        if setter:
            setter(1000)
            return dev, False
    setter = getattr(dev, "set_nonblocking", None)
    if setter:
        setter(True)
        return dev, True
    return dev, False


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("command", choices=["get", "set", "save", "defaults", "info"])
    ap.add_argument("changes", nargs="*", help="name=value, e.g. strip-brightness=120")
    ap.add_argument("--save", action="store_true", help="also write to flash")
    ap.add_argument("--json", action="store_true", help="machine readable output")
    ap.add_argument("--vid", type=lambda x: int(x, 0), default=VID)
    ap.add_argument("--pid", type=lambda x: int(x, 0), default=PID)
    args = ap.parse_args()

    dev, polling = find_device(args.vid, args.pid)

    header = {}

    def request(cmd, payload=b""):
        frame = bytes([cmd, SYNC, LAYOUT_VERSION & 0xFF, LAYOUT_VERSION >> 8]) + payload
        if dev.write(bytes([REPORT_ID]) + frame) < 0:
            sys.exit("could not send the configuration report")
        # The device streams joystick/keyboard reports, so read until the answer
        # for this command shows up rather than a fixed number of reports.
        deadline = time.monotonic() + 2.0
        while time.monotonic() < deadline:
            raw = bytes(dev.read(64))
            if raw and raw[0] == REPORT_ID and raw[1] == REPLY and raw[2] == cmd:
                status, size = raw[3], raw[4]
                if status:
                    sys.exit("device refused the command: %s" % STATUS.get(status, status))
                if size != SETTINGS.size:
                    sys.exit("device sent %d settings bytes, expected %d" % (size, SETTINGS.size))
                header["layout_version"] = raw[5] | raw[6] << 8
                return decode(raw[7:7 + SETTINGS.size])
            if polling:
                time.sleep(0.002)  # reads return at once in this mode
        sys.exit("no reply from the controller (is the firmware up to date?)")

    values = request(CMD_GET)

    if args.command == "set":
        for change in args.changes:
            if "=" not in change:
                sys.exit("expected name=value, got %r" % change)
            name, text = change.split("=", 1)
            if name == "palette":
                colours = [c.replace("#", "").replace("0x", "") for c in text.split(",") if c]
                if not 2 <= len(colours) <= 5:
                    sys.exit("the palette needs 2 to 5 colours")
                values["palette"] = [tuple(int(c[i:i + 2], 16) for i in (0, 2, 4))
                                     for c in colours]
                values["palette"] += [values["palette"][-1]] * (5 - len(colours))
                values["palette_size"] = len(colours)
                continue
            for cli, field, kind in FIELDS:
                if cli == name:
                    values[field] = parse_value(kind, text)
                    break
            else:
                sys.exit("unknown setting %r" % name)
        values = request(CMD_SET, encode(values))

    if args.command in ("save",) or (args.save and args.command == "set"):
        request(CMD_SAVE)
    if args.command == "defaults":
        values = request(CMD_DEFAULTS)
        if args.save:
            request(CMD_SAVE)

    if args.command == "info":
        print("settings report %d, %d byte payload, protocol layout v%d "
              "(the values in controller_config.h are the defaults)" %
              (REPORT_ID, SETTINGS.size, header.get("layout_version", LAYOUT_VERSION)))

    if args.json:
        print(json.dumps({k: list(v) if k == "palette" else v
                          for k, v in values.items()}, indent=2))
    else:
        print("settings in the controller (they are only kept across an unplug with --save):")
        show(values)


if __name__ == "__main__":
    main()
