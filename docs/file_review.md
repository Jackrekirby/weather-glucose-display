# Repository file review

Reviewed on 2026-12-28. Each checked item has been reviewed. The **Clean** and
**Current** columns record the result, and open work is listed below.

Scope covers tracked files and new project files in the working tree. Ignored
local configuration, logs, build products and Git internals are excluded.
Current means consistent with this repository. External services and physical
hardware were not exercised in this review.

## Findings to address

1. **History normalization — resolved.** The regression case with epochs
   `10,20,30,40,20` now retains `10,20,30,40`. Duplicate detection occurs
   before entries are moved.
2. **Weather windows — resolved.** Rain, temperature and wind use the next 12
   hourly timestamps. The temperature range also includes the current value.
   Boundary selection is covered by host tests.
3. **Weather descriptions — resolved.** Each supported code has a distinct,
   OLED-sized description, including freezing conditions and hail.
4. **Small maintenance items — resolved.** Removed unused startup settings and
   arguments, corrected the graph comment, simplified the LED branch, and
   aligned preview text casing.

## Verification

- Python unit tests and syntax checks passed.
- ESP32-C6 compilation with the custom partition passed; the app image is 1,340,160 bytes (limit 2,097,152).
- The wiring SVG was regenerated and checked against the defaults.
- The Bash verification wrapper could not run because WSL virtualization is unavailable; native C++ host tests were not run.

## Per-file checklist

- [x] `.gitignore` — **Clean:** Yes · **Current:** Yes. Covers build output, caches and logs; credentials are no longer stored in source files.
- [x] `.zed/tasks.json` — **Clean:** Yes · **Current:** Yes. Tasks match scripts; upload and deploy require ARDUINO_PORT.
- [x] `README.md` — **Clean:** Yes · **Current:** Yes. Setup, command examples and documentation index match the layout.
- [x] `docs/README.md` — **Clean:** Yes · **Current:** Yes. Indexes current previews, atlases, wiring and historical concepts.
- [x] `docs/generated/atlases/glyph_weather_atlas.json` — **Clean:** Yes · **Current:** Yes. Valid JSON; sprite coordinates and weather-code mapping are generated with the atlas.
- [x] `docs/generated/atlases/glyph_weather_atlas.png` — **Clean:** Yes · **Current:** Yes. Valid PNG; regenerated successfully from its source generator.
- [x] `docs/generated/atlases/glyph_weather_preview.png` — **Clean:** Yes · **Current:** Yes. Valid PNG; regenerated successfully from its source generator.
- [x] `docs/generated/atlases/trend_arrows_atlas.png` — **Clean:** Yes · **Current:** Yes. Valid PNG; regenerated successfully from its source generator.
- [x] `docs/generated/atlases/trend_arrows_preview.png` — **Clean:** Yes · **Current:** Yes. Valid PNG; regenerated successfully from its source generator.
- [x] `docs/generated/wiring/board_wiring.svg` — **Clean:** Yes · **Current:** Yes. Generated logical wiring for the board, OLED, onboard LED and button.
- [x] `docs/file_review.md` — **Clean:** Yes · **Current:** Yes. This review records the scope, findings and checks.
- [x] `docs/generated/previews/oled/glucose_detail_preview.png` — **Clean:** Yes · **Current:** Yes. Valid enlarged PNG generated from the preview script.
- [x] `docs/generated/previews/oled/glucose_preview.png` — **Clean:** Yes · **Current:** Yes. Preview text casing matches firmware.
- [x] `docs/generated/previews/native/glucose_detail_screen.png` — **Clean:** Yes · **Current:** Yes. Valid 128×64 PNG generated from the preview script.
- [x] `docs/generated/previews/native/glucose_screen.png` — **Clean:** Yes · **Current:** Yes. Native preview text casing matches firmware.
- [x] `docs/generated/previews/native/startup_screen.png` — **Clean:** Yes · **Current:** Illustrative. Shows one fixed startup phase.
- [x] `docs/generated/previews/native/time_screen.png` — **Clean:** Yes · **Current:** Yes. Valid 128×64 PNG generated from the preview script.
- [x] `docs/generated/previews/native/weather_screen.png` — **Clean:** Yes · **Current:** Yes. Valid 128×64 PNG generated from the preview script.
- [x] `docs/generated/previews/oled/startup_preview.png` — **Clean:** Yes · **Current:** Illustrative. Shows one fixed startup phase; the device advances through phases.
- [x] `docs/generated/previews/oled/time_preview.png` — **Clean:** Yes · **Current:** Yes. Valid enlarged PNG generated from the preview script.
- [x] `docs/generated/previews/oled/weather_preview.png` — **Clean:** Yes · **Current:** Yes. Valid enlarged PNG generated from the preview script.
- [x] `firmware/weather_glucose_display/display_config.cpp/.h` — **Clean:** Yes · **Current:** Yes. Phone-entered credentials and weather location are stored in ESP32 Preferences.
- [x] `firmware/weather_glucose_display/diagnostics.cpp` — **Clean:** Yes · **Current:** Yes. Periodic status summary matches the current logging format.
- [x] `firmware/weather_glucose_display/diagnostics.h` — **Clean:** Yes · **Current:** Yes. Small interface matches its implementation.
- [x] `firmware/weather_glucose_display/display_core.h` — **Clean:** Yes · **Current:** Yes. Duplicate detection precedes insertion; finding 1 is resolved.
- [x] `firmware/weather_glucose_display/glucose.cpp` — **Clean:** Yes · **Current:** Not live-tested. Parsing, polling and history integration reviewed; live LibreLinkUp behavior was not tested.
- [x] `firmware/weather_glucose_display/glucose.h` — **Clean:** Yes · **Current:** Yes. Declarations match the implementation.
- [x] `firmware/weather_glucose_display/history.cpp` — **Clean:** Yes · **Current:** Yes. Loading uses the corrected normalization.
- [x] `firmware/weather_glucose_display/history.h` — **Clean:** Yes · **Current:** Yes. Public history interface matches callers.
- [x] `firmware/weather_glucose_display/led.cpp` — **Clean:** Yes · **Current:** Yes. The glucose branch no longer repeats the page and validity checks.
- [x] `firmware/weather_glucose_display/led.h` — **Clean:** Yes · **Current:** Yes. Small interface matches its implementation.
- [x] `firmware/weather_glucose_display/screen.cpp` — **Clean:** Yes · **Current:** Yes. Startup arguments and graph comments match the implementation.
- [x] `firmware/weather_glucose_display/screen.h` — **Clean:** Yes · **Current:** Yes. Page enum and screen interface match the implementation.
- [x] `firmware/weather_glucose_display/display_log.cpp` — **Clean:** Yes · **Current:** Yes. Key-value output and level filtering match the documented format.
- [x] `firmware/weather_glucose_display/display_log.h` — **Clean:** Yes · **Current:** Yes. Field overloads and logging macros match their callers.
- [x] `firmware/weather_glucose_display/display_types.h` — **Clean:** Yes · **Current:** Yes. Weather and glucose structures match current consumers.
- [x] `firmware/weather_glucose_display/time_service.cpp` — **Clean:** Yes · **Current:** Yes. Time synchronization state is used by startup and diagnostics.
- [x] `firmware/weather_glucose_display/time_service.h` — **Clean:** Yes · **Current:** Yes. Declarations match the implementation.
- [x] `firmware/weather_glucose_display/weather.cpp` — **Clean:** Yes · **Current:** Yes. Forecast windows and condition descriptions are aligned.
- [x] `firmware/weather_glucose_display/weather_conditions.h` — **Clean:** Yes · **Current:** Yes. All supported codes have distinct display text.
- [x] `firmware/weather_glucose_display/weather.h` — **Clean:** Yes · **Current:** Yes. Weather snapshot and task declarations match callers.
- [x] `firmware/weather_glucose_display/weather_window.h` — **Clean:** Yes · **Current:** Yes. Shared forecast-window selection is covered by host tests.
- [x] `firmware/weather_glucose_display/weather_glucose_display.ino` — **Clean:** Yes · **Current:** Yes. Setup and loop call the current modules in the intended order.
- [x] `firmware/weather_glucose_display/weather_sprites.h` — **Clean:** Yes · **Current:** Yes. Generated header matches the weather atlas generator after regeneration.
- [x] `scripts/common.sh` — **Clean:** Yes · **Current:** Yes. Shared path, CLI discovery and logging helpers are used by the scripts.
- [x] `scripts/compile.sh` — **Clean:** Yes · **Current:** Yes. Build options match upload and verification defaults.
- [x] `scripts/deploy.sh` — **Clean:** Yes · **Current:** Yes. Verifies, uploads the resulting build and starts monitoring.
- [x] `scripts/monitor.sh` — **Clean:** Yes · **Current:** Yes. Handles explicit or uniquely detected ports and log paths.
- [x] `scripts/ports.sh` — **Clean:** Yes · **Current:** Yes. Lists boards through the shared CLI discovery helper.
- [x] `scripts/upload.sh` — **Clean:** Yes · **Current:** Yes. Compiles by default; skip-compile checks for the build artifact.
- [x] `scripts/verify.sh` — **Clean:** Yes · **Current:** Yes. Runs host tests, Python syntax checks and compilation.
- [x] `tests/run_tests.sh` — **Clean:** Yes · **Current:** Yes. Builds and runs the host test executable in a temporary directory.
- [x] `tests/test_wiring_diagram.py` — **Clean:** Yes · **Current:** Yes. Checks configured pins and invalid definitions.
- [x] `tests/test_display_core.cpp` — **Clean:** Yes · **Current:** Yes. Covers duplicate normalization and weather-window selection.
- [x] `tools/adafruit_gfx_font_license.txt` — **Clean:** Yes · **Current:** Yes. License accompanies the copied bitmap font data.
- [x] `tools/fetch_glucose_sample.py` — **Clean:** Yes · **Current:** Not live-tested. Local helper reviewed for structure; no account request was made during this review.
- [x] `tools/generate_glyph_atlas.py` — **Clean:** Yes · **Current:** Yes. Regenerates atlas, metadata, viewing sheet and firmware sprites.
- [x] `tools/generate_oled_previews.py` — **Clean:** Yes · **Current:** Yes. Text casing matches firmware; startup remains an illustrative fixed frame.
- [x] `tools/generate_trend_atlas.py` — **Clean:** Yes · **Current:** Yes. Regenerates arrow sheets and checks pixel symmetry.
- [x] `tools/generate_wiring_diagram.py` — **Clean:** Yes · **Current:** Yes. Renders GPIO labels from the selected configuration.
