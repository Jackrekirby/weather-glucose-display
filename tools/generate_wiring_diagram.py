#!/usr/bin/env python3
"""Generate a logical ESP32-C6 wiring diagram from the pin configuration."""
import argparse
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
FIRMWARE = ROOT / "firmware" / "weather_glucose_display"
OUTPUT = ROOT / "docs" / "diagrams" / "board_wiring.svg"
PIN_NAMES = ("OLED_SDA", "OLED_SCL", "OLED_ADDRESS", "LED_PIN", "BUTTON_PIN")


def parse_pins(text):
    values = {}
    for line in text.splitlines():
        match = re.match(r"^\s*#\s*define\s+(\w+)\s+(.+)", line)
        if not match or match.group(1) not in PIN_NAMES:
            continue
        value = re.split(r"//|/\*", match.group(2), maxsplit=1)[0].strip().strip("() ")
        value = re.sub(r"[uUlL]+$", "", value)
        if not re.fullmatch(r"0[xX][0-9a-fA-F]+|[0-9]+", value):
            raise ValueError(f"{match.group(1)} must be a numeric literal")
        values[match.group(1)] = int(value, 16 if value.lower().startswith("0x") else 10)
    missing = [name for name in PIN_NAMES if name not in values]
    if missing:
        raise ValueError("Missing definitions: " + ", ".join(missing))
    pins = [values[name] for name in ("OLED_SDA", "OLED_SCL", "LED_PIN", "BUTTON_PIN")]
    if len(set(pins)) != len(pins):
        raise ValueError("OLED, LED and button GPIOs must be distinct")
    return values


def render_svg(pins):
    sda, scl = pins["OLED_SDA"], pins["OLED_SCL"]
    led, button, address = pins["LED_PIN"], pins["BUTTON_PIN"], pins["OLED_ADDRESS"]
    return f"""<svg xmlns="http://www.w3.org/2000/svg" width="1000" height="660" viewBox="0 0 1000 660" role="img" aria-labelledby="title desc">
  <title id="title">ESP32-C6 display wiring</title>
  <desc id="desc">Logical connections for the OLED, onboard NeoPixel and normally open page button. GPIO labels come from the firmware configuration.</desc>
  <style>
    .title {{ font: 700 25px system-ui,sans-serif; fill: #17252e }}
    .sub {{ font: 14px system-ui,sans-serif; fill: #53636e }}
    .heading {{ font: 700 19px system-ui,sans-serif; fill: #17252e }}
    .label {{ font: 15px ui-monospace,monospace; fill: #17252e }}
    .small {{ font: 13px system-ui,sans-serif; fill: #53636e }}
    .wire {{ fill: none; stroke-width: 3; stroke-linecap: round; stroke-linejoin: round }}
    .pin {{ fill: #fff; stroke: #354854; stroke-width: 2 }}
  </style>
  <rect width="1000" height="660" fill="#eef2f4"/>
  <text x="40" y="38" class="title">ESP32-C6 display wiring</text>
  <text x="40" y="65" class="sub">Logical connections · GPIO labels follow the firmware configuration</text>

  <rect x="40" y="100" width="310" height="450" rx="14" fill="#fff" stroke="#607884" stroke-width="2"/>
  <text x="65" y="134" class="heading">ESP32-C6</text>
  <text x="65" y="154" class="small">Development board</text>
  <g class="label" text-anchor="end">
    <text x="330" y="185">3V3</text>
    <text x="330" y="230">GND</text>
    <text x="330" y="275">GPIO {sda}</text>
    <text x="330" y="320">GPIO {scl}</text>
    <text x="330" y="485">GPIO {button}</text>
  </g>
  <rect x="64" y="350" width="262" height="78" rx="9" fill="#edf5f5" stroke="#9bb7b8"/>
  <circle cx="86" cy="379" r="8" fill="#e66a64"/>
  <circle cx="98" cy="379" r="8" fill="#69b879" fill-opacity=".85"/>
  <circle cx="92" cy="390" r="8" fill="#659be1" fill-opacity=".85"/>
  <text x="116" y="379" class="heading" style="font-size:16px">Onboard LED</text>
  <text x="116" y="402" class="label">GPIO {led}</text>
  <text x="65" y="524" class="small">Button uses internal pull-up</text>
  <text x="195" y="543" class="small" text-anchor="middle">GND</text>

  <rect x="670" y="100" width="290" height="260" rx="14" fill="#fff" stroke="#607884" stroke-width="2"/>
  <text x="690" y="130" class="heading">OLED screen</text>
  <g class="label">
    <text x="690" y="185">VCC</text>
    <text x="690" y="230">GND</text>
    <text x="690" y="275">SDA</text>
    <text x="690" y="320">SCL</text>
  </g>
  <rect x="798" y="150" width="140" height="65" rx="6" fill="#18252f" stroke="#536773" stroke-width="2"/>
  <text x="868" y="188" text-anchor="middle" fill="#fff" style="font:14px monospace">128×64</text>
  <text x="798" y="240" class="small">SSD1306</text>
  <text x="798" y="260" class="small">I²C 0x{address:02X}</text>

  <rect x="670" y="400" width="290" height="160" rx="14" fill="#fff" stroke="#607884" stroke-width="2"/>
  <text x="690" y="430" class="heading">Page button</text>
  <text x="825" y="430" class="small">Normally open</text>
  <g class="label">
    <text x="690" y="457">GPIO {button}</text>
    <text x="690" y="527">GND</text>
  </g>
  <g class="wire" stroke="#536773" stroke-width="2">
    <path d="M670 465 H775 M775 465 L825 445 M850 465 H905 V535 H670"/>
  </g>
  <circle cx="775" cy="465" r="4" class="pin"/>
  <circle cx="850" cy="465" r="4" class="pin"/>

  <g class="wire">
    <path d="M350 180 H670" stroke="#c3493e"/>
    <path d="M350 225 H670" stroke="#465967"/>
    <path d="M350 270 H670" stroke="#197b9a"/>
    <path d="M350 315 H670" stroke="#a16a22"/>
    <path d="M350 480 H510 V465 H670" stroke="#7554a3"/>
    <path d="M195 550 V600 H630 V535 H670" stroke="#465967"/>
  </g>
  <g class="small">
    <text x="410" y="171" fill="#a83730">3.3 V power</text>
    <text x="410" y="216">Common ground</text>
    <text x="410" y="261" fill="#166b87">I²C data · GPIO {sda}</text>
    <text x="410" y="306" fill="#8c5919">I²C clock · GPIO {scl}</text>
    <text x="410" y="469" fill="#674595">Button signal</text>
    <text x="365" y="591">Button ground</text>
  </g>
  <g class="pin">
    <circle cx="350" cy="180" r="4"/><circle cx="670" cy="180" r="4"/>
    <circle cx="350" cy="225" r="4"/><circle cx="670" cy="225" r="4"/>
    <circle cx="350" cy="270" r="4"/><circle cx="670" cy="270" r="4"/>
    <circle cx="350" cy="315" r="4"/><circle cx="670" cy="315" r="4"/>
    <circle cx="350" cy="480" r="4"/><circle cx="670" cy="465" r="4"/>
    <circle cx="195" cy="550" r="4"/><circle cx="670" cy="535" r="4"/>
  </g>
  <text x="40" y="639" class="sub">Check the labels on your specific board and OLED module for physical pin positions.</text>
</svg>
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    default = FIRMWARE / "config.h"
    if not default.exists():
        default = FIRMWARE / "config.example.h"
    parser.add_argument("--config", type=Path, default=default, help="Pin configuration header")
    parser.add_argument("--output", type=Path, default=OUTPUT, help="Destination SVG")
    parser.add_argument("--check", action="store_true", help="Check the existing SVG without writing")
    args = parser.parse_args()
    try:
        svg = render_svg(parse_pins(args.config.read_text()))
        if args.check:
            if not args.output.exists() or args.output.read_text() != svg:
                print(f"Diagram is out of date: {args.output}", file=sys.stderr)
                return 1
        else:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_text(svg)
            print(f"Wrote {args.output} from {args.config}")
    except (OSError, ValueError) as error:
        print(f"Cannot generate wiring diagram: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
