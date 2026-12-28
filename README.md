# ESP32-C6 Weather and Glucose Display

An Arduino sketch for a 128×64 SSD1306 OLED, a NeoPixel LED, weather forecasts
and LibreLinkUp glucose history.

## Project layout

```text
firmware/weather_glucose_display/
  weather_glucose_display.ino  Setup and main loop
  time_service.cpp/.h           Clock synchronisation
  weather.cpp/.h                Weather fetching and state
  glucose.cpp/.h                Glucose fetching and state
  history.cpp/.h                History storage and retrieval
  screen.cpp/.h                 OLED pages, startup and button handling
  led.cpp/.h                    NeoPixel behavior
  display_config.cpp/.h         Runtime settings in ESP32 Preferences
  display_log.cpp/.h             Structured device logging
  provisioning.cpp/.h            Temporary setup Wi-Fi and phone form
  display_types.h                 Shared data structures
  display_core.h                  History and time helpers
  display_defaults.h              Non-secret hardware/service defaults
  partitions.csv                  2 MB single-app layout preserving LittleFS
tools/
  fetch_glucose_sample.py       Local LibreLinkUp reading utility
  generate_oled_previews.py     Generate illustrative OLED previews
docs/
  generated/
    atlases/                   Sprite sheets and coordinate metadata
    wiring/                    Generated wiring diagrams
    previews/
      oled/                    Enlarged OLED previews
      native/                  Native 128×64 images
tests/
  test_display_core.cpp         Host-side tests
  run_tests.sh                  Test runner
```

Each firmware module exposes its interface in a header and keeps its
implementation in the corresponding `.cpp` file. The main sketch starts the
background tasks and drives the main loop.

## Setup

1. Install the ESP32 Arduino board package and select an ESP32-C6 board. In
   Arduino IDE, choose **Tools → Partition Scheme → Custom**; the project
   `partitions.csv` allocates a 2 MB application slot and keeps the default
   LittleFS offset and size. The larger single app slot does not support OTA;
   this project deploys over USB serial.
2. Install the libraries below using Arduino Library Manager.
3. Open `firmware/weather_glucose_display/weather_glucose_display.ino` and upload
   the sketch. The sketch uses LittleFS for rolling glucose history.
4. The display shows a QR code for its temporary setup network. Scan it to join,
   then open `http://192.168.4.1` if the phone does not open the setup page
   automatically. Enter Wi-Fi and LibreLinkUp details, weather coordinates and
   save; the device restarts and connects using them. Credentials are entered
   through the phone page and stored in ESP32 Preferences, not source files.

To reconfigure an already set-up device, long-press the button on the Time page
to start the setup network. The OLED shows the Wi-Fi QR code alongside the
network name, setup password and local URL. Long-press again on the Time page
to close setup. A short click cycles display pages; long-pressing the Glucose
page changes its graph resolution. Screen and LED settings are edited on the
phone page. The password **Show** buttons reveal only text currently entered in
the form; saved passwords are never sent back to the phone. Blank password
fields keep their saved passwords. The page shows the saved Wi-Fi network name
and LibreLinkUp email, but never exposes or pre-fills saved passwords.

Weather latitude and longitude are editable on the phone page. Its timezone is
autofilled from the phone's browser timezone when available and remains editable.
This setup page is served over local HTTP, so browser GPS geolocation is not
available. A trusted HTTPS page cannot be provided by a standalone ESP32 portal
without certificate and transport complications; copy coordinates from a map
app instead.

Configuration is served locally by the ESP32; no GitHub page or cloud service
receives the credentials. The setup network uses a random WPA2 password shown
on the physical display, so wireless traffic is encrypted on that network. The
setup page itself uses local HTTP rather than end-to-end HTTPS; anyone who can
join that temporary network could potentially observe form traffic. Wi-Fi and
LibreLinkUp credentials are stored in ESP32 Preferences (NVS), which this
firmware does not encrypt at the application level.

The custom partition keeps the existing NVS and LittleFS offsets/sizes while
expanding the app slot to 2 MB. This avoids moving the glucose-history
filesystem when changing from the standard partition layout, but removes the
second app slot used for OTA updates. Back up important device data before
changing partition tables.

The sketch folder and the main `.ino` file share a name as required by Arduino.

## Page button

Connect a normally open tactile button between `BUTTON_PIN` and GND. The sketch
enables the internal pull-up. Check continuity to identify opposite switched
sides of the button. See the [board wiring diagram](docs/generated/wiring/board_wiring.svg)
for the OLED, onboard LED and button connections.

Regenerate the logical diagram after changing pin settings.

```sh
python3 tools/generate_wiring_diagram.py
```

The generator reads pin defaults from `firmware/weather_glucose_display/display_defaults.h`.
Use `--defaults PATH` to select another header or `--check` to compare the SVG
without writing it. Check the labels on your physical board
and OLED module for connector positions.

The button cycles through Time, Weather, Glucose and Glucose Detail with a short
click. Long-press on Time opens or closes phone setup; long-press on the Glucose
page cycles its requested graph range through 1h, 2h, 4h and 8h. The graph starts
at 8h, but limits the displayed window to the available history tier (1h below
one hour of data, 2h below two hours, 4h below four hours, otherwise 8h). A
press while dimmed wakes the screen without changing pages. A press during
startup dismisses the status screen and advances to the next page. Long-press
no longer edits settings on-device.

Screen and LED controls are now on the phone page and save to ESP32 Preferences.
It exposes active and dim OLED contrast (0..255), VCOMH (0x00, 0x20, 0x30 or
0x40), precharge phases (1..15), LED brightness and temporal duty (0..255), and
dim-after timing (always dim, 1..300 seconds, or never dim). The reset button restores only screen and LED defaults. At 0 seconds, the screen uses the dim profile
continuously and does not require a wake click. Adjust `BUTTON_PIN` and
`BUTTON_DEBOUNCE_MS` in `firmware/weather_glucose_display/display_defaults.h` as needed.

## History and display behavior

The device keeps glucose history in RAM and saves batches to LittleFS when it is
available. It tries the backup if the primary history file fails structural
validation. A failed filesystem mount leaves history in RAM for that session.
The sketch never formats the filesystem automatically. Provision a LittleFS
partition before using persistent history on a new board. Formatting erases
existing files.

Glucose readings require a synchronized clock and a recent measurement
timestamp. Older or future-dated readings are rejected. Graph lines break when
samples are more than 12 minutes apart. Historical points are recovered from
the available LibreLinkUp graph response.

## Arduino libraries

Install these libraries:

- **Adafruit SSD1306**
- **Adafruit GFX Library**
- **Adafruit BusIO** (dependency of Adafruit display libraries)
- **Adafruit NeoPixel**
- **ArduinoJson**

These are provided by the ESP32 Arduino core:

- WiFi, WiFiClientSecure, HTTPClient, WebServer, DNSServer, Preferences
- Wire, LittleFS, time, mbedTLS, and the ESP32 QR code generator

## Utilities and previews

- Run `python3 tools/fetch_glucose_sample.py` to fetch a reading using the local
  configuration.
- Run `python3 tools/generate_oled_previews.py` to regenerate the illustrative
  images in `docs/generated/previews/`.
- Run `python3 tools/generate_glyph_atlas.py` to regenerate the glyph and weather
  atlas and the firmware weather sprite header.
- Run `python3 tools/generate_trend_atlas.py` to regenerate the trend arrow atlas.
- Run `python3 tools/generate_wiring_diagram.py` to regenerate the wiring diagram.
- Browse the [documentation index](docs/README.md) for previews, atlases,
  and wiring.

## Local tests

Run `./tests/run_tests.sh` with Python 3 and a C++11 compiler. The tests cover wiring
diagram generation, history
ordering and validation, timestamp parsing, elapsed-time rollover, and
measurement acceptance. ESP32-C6 hardware and network integration still
require testing on the device.

## Using Zed or the terminal

Install [Arduino CLI](https://arduino.github.io/arduino-cli/latest/installation/)
and the ESP32 board package and libraries listed above. The scripts also
recognize the CLI bundled with Arduino IDE on macOS. Set `ARDUINO_CLI` to an
executable path if it is installed elsewhere. Python 3, Bash and a C++11
compiler are required for verification.

Open this repository in Zed and use **task: spawn** from the command palette.
The project includes Firmware: Verify, Firmware: Compile, Firmware: Upload,
Serial: List ports and Serial: Monitor and log tasks. See the
[Zed task documentation](https://zed.dev/docs/tasks).

The same commands work in a terminal from any directory when invoked by path.

```sh
./scripts/verify.sh                 # host tests, Python syntax and firmware build
./scripts/compile.sh                # compile only
./scripts/ports.sh                  # list detected serial ports
./scripts/upload.sh --port /dev/cu.usbmodem12345  # compile and flash
./scripts/monitor.sh --port /dev/cu.usbmodem12345
```

The monitor defaults to 115200 baud. With no port specified, it uses the sole
detected USB serial port when possible. If several ports are present, pass
`--port` or set `ARDUINO_PORT` in the environment used to launch Zed.
Use `--baud 115200` to override the baud rate and `--file path/to/serial.log`
to choose a log file. Press Ctrl-C to stop monitoring. Arduino CLI's
[monitor reference](https://docs.arduino.cc/arduino-cli/commands-reference/arduino-cli_monitor)
lists its serial options.

Build, verification and serial output appears in the terminal and is saved
under `logs/` by default. Logs are ignored by Git. Serial logs can contain
personal glucose readings and device information, so review them before sharing.
Set `LOG_DIR`, `BUILD_DIR` or `ARDUINO_FQBN` to override the default log
directory, build directory or board identifier. The default ESP32-C6 board
identifier enables USB CDC on boot so firmware logs use the USB serial port. Compilation does not upload
firmware to the board.

### Uploading

The upload script compiles first, then flashes the selected board. Select the
port with `--port` or set `ARDUINO_PORT` in the environment used to launch
Zed. The Zed upload task requires that environment variable. Close any serial
monitor using the port before uploading. Upload output is also saved in
`logs/`. See the [Arduino CLI upload reference](https://docs.arduino.cc/arduino-cli/commands-reference/arduino-cli_upload/).

### All-in-one deployment

Run verification, compilation, upload and the live serial monitor in sequence.

```sh
./scripts/deploy.sh --port /dev/cu.usbmodem12345
```

The pipeline stops if a step fails. It compiles once and uploads that build.
Serial output appears in the terminal and is saved under `logs/`. Use
`--file logs/device.log` for a specific serial log and `--baud 115200` to
override the baud rate. Press Ctrl-C to stop monitoring.

In Zed, run **Firmware: Verify, upload and monitor** from the task picker.
Set `ARDUINO_PORT` in the environment used to launch Zed first. The script
flashes the selected board after verification succeeds.

### Firmware logging

Firmware messages use one line per event in key-value format. For example

```text
uptime_ms=30124 level=info component=wifi event=status_changed status="connected" status_code=3
uptime_ms=30210 level=info component=system event=health heap_bytes=231000 wifi="connected" time="ready" weather="ready" weather_age_s=12 glucose="fresh" glucose_age_s=45 history="flash" oled="ready"
```

`uptime_ms` is elapsed device time. A negative age means no usable timestamp
is available. Health summaries run every 10 seconds during the first minute,
then every `DIAGNOSTICS_INTERVAL_MS`. Set `DISPLAY_LOG_LEVEL` in
`firmware/weather_glucose_display/display_defaults.h` to 0 for debug, 1 for info,
2 for warnings or 3 for errors.
Application logs omit raw API bodies and glucose values. ESP32 framework output
may use its own format. Script-generated messages use UTC `timestamp`,
`level`, `component` and `event` fields. Arduino CLI and compiler output is
preserved as emitted.
