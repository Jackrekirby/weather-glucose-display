import sys
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from generate_wiring_diagram import parse_pins, render_svg


class WiringDiagramTest(unittest.TestCase):
    CONFIG = """
    #define OLED_SDA 6
    #define OLED_SCL 7
    #define OLED_ADDRESS 0x3C
    #define LED_PIN 8
    #define BUTTON_PIN 5
    """

    def test_configured_pins_are_rendered(self):
        config = self.CONFIG.replace("OLED_SDA 6", "OLED_SDA 12").replace("LED_PIN 8", "LED_PIN 18")
        svg = render_svg(parse_pins(config))
        ET.fromstring(svg)
        self.assertIn("GPIO 12", svg)
        self.assertIn("GPIO 18", svg)
        self.assertIn("I²C 0x3C", svg)

    def test_missing_or_duplicate_pins_fail(self):
        with self.assertRaises(ValueError):
            parse_pins(self.CONFIG.replace("#define LED_PIN 8", ""))
        with self.assertRaises(ValueError):
            parse_pins(self.CONFIG.replace("BUTTON_PIN 5", "BUTTON_PIN 6"))


if __name__ == "__main__":
    unittest.main()
