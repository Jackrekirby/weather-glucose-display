# ESP32-C6 Weather and Glucose Display

Arduino sketch for a 128×64 SSD1306 display with Wi-Fi weather forecasts, local glucose history, and LibreLinkUp readings.

## Setup

1. Install the ESP32 Arduino board package and select an ESP32-C6 board.
2. Copy `config.example.h` to `config.h` and enter Wi-Fi and LibreLinkUp credentials locally. `config.h` is ignored by Git.
3. Install the libraries listed below using Arduino Library Manager.
4. Open `exp_dec26.ino` and upload the sketch. The sketch uses LittleFS for the rolling glucose history.

## Page button

Connect a normally open tactile button between GPIO 5 and GND. The sketch enables the internal pull-up, so no external resistor is required. Place the switch across the breadboard centre gap and connect one leg from each switched side. Check continuity if the leg pairs are unclear.

Each press cycles Time, Weather and Glucose. Adjust `BUTTON_PIN` and `BUTTON_DEBOUNCE_MS` in `config.h` as needed.

## Arduino libraries

Install these libraries:

- **Adafruit SSD1306**
- **Adafruit GFX Library**
- **Adafruit BusIO** (dependency of Adafruit display libraries)
- **Adafruit NeoPixel**
- **ArduinoJson**

These are provided by the ESP32 Arduino core and do not need separate installation:

- WiFi, WiFiClientSecure, HTTPClient
- Wire, LittleFS, time, and mbedTLS

## Local utilities

- `examples/check_librelinkup.py` tests LibreLinkUp credentials and fetches a reading.
- `examples/generate_oled_images.py` generates illustrative 128×64 startup and glucose screen previews.
- `mockups/` contains earlier layout and animation concepts.
