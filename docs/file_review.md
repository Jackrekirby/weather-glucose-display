# Repository file review

Reviewed on 2026-12-23. Each checked item has been reviewed. The **Clean** and
**Current** columns record the result, and open work is listed below.

Scope covers tracked files and new project files in the working tree. Ignored
local configuration, logs, build products and Git internals are excluded.
Current means consistent with this repository. External services and physical
hardware were not exercised in this review.

## Findings to address

1. **History normalization** — `normalizeHistory` shifts entries before checking
   for a duplicate. A host reproduction with epochs `10,20,30,40,20` returned
   `10,20,30,30` instead of `10,20,30,40`. Check for duplicates before moving
   entries and add a regression test.
2. **Weather windows** — wind uses the next 12 hourly timestamps, while rain and
   temperature use the first 13 entries returned. Align the intended time window
   and test boundary cases.
3. **Weather descriptions** — sprites distinguish freezing conditions, hail and
   intensity, while the displayed descriptions group these into broad categories.
   Decide whether the shorter wording should remain.
4. **Small maintenance items** — remove or use the unused boot animation settings,
   tidy the startup arguments and graph comment, and align preview text casing.

## Verification

- Host tests, Python syntax checks and ESP32-C6 compilation passed.
- All PNG CRCs, SVG parsing and JSON parsing passed.
- Atlas and preview generators ran successfully.
- The history reproduction above is an additional check and currently fails
  the expected behavior.

## Per-file checklist

- [x] `.gitignore` — **Clean:** Yes · **Current:** Yes. Covers local configuration, build output, caches and logs.
- [x] `.zed/tasks.json` — **Clean:** Yes · **Current:** Yes. Tasks match scripts; upload and deploy require ARDUINO_PORT.
- [x] `README.md` — **Clean:** Yes · **Current:** Yes. Setup, command examples and documentation index match the layout.
- [x] `docs/README.md` — **Clean:** Yes · **Current:** Yes. Indexes current previews, atlases, wiring and historical concepts.
- [x] `docs/atlases/glyph_weather_atlas.json` — **Clean:** Yes · **Current:** Yes. Valid JSON; sprite coordinates and weather-code mapping are generated with the atlas.
- [x] `docs/atlases/glyph_weather_atlas.png` — **Clean:** Yes · **Current:** Yes. Valid PNG; regenerated successfully from its source generator.
- [x] `docs/atlases/glyph_weather_preview.png` — **Clean:** Yes · **Current:** Yes. Valid PNG; regenerated successfully from its source generator.
- [x] `docs/atlases/trend_arrows_atlas.png` — **Clean:** Yes · **Current:** Yes. Valid PNG; regenerated successfully from its source generator.
- [x] `docs/atlases/trend_arrows_preview.png` — **Clean:** Yes · **Current:** Yes. Valid PNG; regenerated successfully from its source generator.
- [x] `docs/concepts/display_layouts.svg` — **Clean:** Yes · **Current:** Historical. Valid SVG; retained as an earlier design exploration.
- [x] `docs/concepts/history_forecast.svg` — **Clean:** Yes · **Current:** Historical. Valid SVG; retained as an earlier design exploration.
- [x] `docs/concepts/startup_animation.svg` — **Clean:** Yes · **Current:** Historical. Valid SVG; retained as an earlier design exploration.
- [x] `docs/diagrams/button_wiring.svg` — **Clean:** Yes · **Current:** Yes. Valid SVG; GPIO 5 and GND match the example configuration.
- [x] `docs/file_review.md` — **Clean:** Yes · **Current:** Yes. This review records the scope, findings and checks.
- [x] `docs/previews/glucose_detail_preview.png` — **Clean:** Yes · **Current:** Yes. Valid enlarged PNG generated from the preview script.
- [x] `docs/previews/glucose_preview.png` — **Clean:** Yes · **Current:** Review. Preview uses 8H and 32S; firmware prints 8h and 32s.
- [x] `docs/previews/native/glucose_detail_screen.png` — **Clean:** Yes · **Current:** Yes. Valid 128×64 PNG generated from the preview script.
- [x] `docs/previews/native/glucose_screen.png` — **Clean:** Yes · **Current:** Review. Preview uses 8H and 32S; firmware prints 8h and 32s.
- [x] `docs/previews/native/startup_screen.png` — **Clean:** Yes · **Current:** Illustrative. Shows one fixed startup phase.
- [x] `docs/previews/native/time_screen.png` — **Clean:** Yes · **Current:** Yes. Valid 128×64 PNG generated from the preview script.
- [x] `docs/previews/native/weather_screen.png` — **Clean:** Yes · **Current:** Yes. Valid 128×64 PNG generated from the preview script.
- [x] `docs/previews/startup_preview.png` — **Clean:** Yes · **Current:** Illustrative. Shows one fixed startup phase; the device advances through phases.
- [x] `docs/previews/time_preview.png` — **Clean:** Yes · **Current:** Yes. Valid enlarged PNG generated from the preview script.
- [x] `docs/previews/weather_preview.png` — **Clean:** Yes · **Current:** Yes. Valid enlarged PNG generated from the preview script.
- [x] `firmware/weather_glucose_display/config.example.h` — **Clean:** Review · **Current:** Review. BOOT_ANIMATION_FRAMES and BOOT_ANIMATION_DELAY are unused; remove or document them.
- [x] `firmware/weather_glucose_display/diagnostics.cpp` — **Clean:** Yes · **Current:** Yes. Periodic status summary matches the current logging format.
- [x] `firmware/weather_glucose_display/diagnostics.h` — **Clean:** Yes · **Current:** Yes. Small interface matches its implementation.
- [x] `firmware/weather_glucose_display/display_core.h` — **Clean:** Review · **Current:** Review. normalizeHistory can corrupt earlier output when a duplicate follows later points; see finding 1.
- [x] `firmware/weather_glucose_display/glucose.cpp` — **Clean:** Yes · **Current:** Not live-tested. Parsing, polling and history integration reviewed; live LibreLinkUp behavior was not tested.
- [x] `firmware/weather_glucose_display/glucose.h` — **Clean:** Yes · **Current:** Yes. Declarations match the implementation.
- [x] `firmware/weather_glucose_display/history.cpp` — **Clean:** Yes · **Current:** Review. Loading calls normalizeHistory; duplicate recovery inherits finding 1.
- [x] `firmware/weather_glucose_display/history.h` — **Clean:** Yes · **Current:** Yes. Public history interface matches callers.
- [x] `firmware/weather_glucose_display/led.cpp` — **Clean:** Review · **Current:** Yes. Redundant page check and uneven indentation in the glucose branch.
- [x] `firmware/weather_glucose_display/led.h` — **Clean:** Yes · **Current:** Yes. Small interface matches its implementation.
- [x] `firmware/weather_glucose_display/screen.cpp` — **Clean:** Review · **Current:** Review. Unused startup frame argument, implicit final spinner coordinate and outdated graph comment; see findings 3–4.
- [x] `firmware/weather_glucose_display/screen.h` — **Clean:** Yes · **Current:** Yes. Page enum and screen interface match the implementation.
- [x] `firmware/weather_glucose_display/station_log.cpp` — **Clean:** Yes · **Current:** Yes. Key-value output and level filtering match the documented format.
- [x] `firmware/weather_glucose_display/station_log.h` — **Clean:** Yes · **Current:** Yes. Field overloads and logging macros match their callers.
- [x] `firmware/weather_glucose_display/station_types.h` — **Clean:** Yes · **Current:** Yes. Weather and glucose structures match current consumers.
- [x] `firmware/weather_glucose_display/time_service.cpp` — **Clean:** Yes · **Current:** Yes. Time synchronization state is used by startup and diagnostics.
- [x] `firmware/weather_glucose_display/time_service.h` — **Clean:** Yes · **Current:** Yes. Declarations match the implementation.
- [x] `firmware/weather_glucose_display/weather.cpp` — **Clean:** Review · **Current:** Review. Forecast windows differ between wind and rain/temperature; condition text is generic for detailed codes.
- [x] `firmware/weather_glucose_display/weather.h` — **Clean:** Yes · **Current:** Yes. Weather snapshot and task declarations match callers.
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
- [x] `tests/test_display_core.cpp` — **Clean:** Review · **Current:** Review. Add a regression case for duplicate normalization and tests for weather-window selection.
- [x] `tools/adafruit_gfx_font_license.txt` — **Clean:** Yes · **Current:** Yes. License accompanies the copied bitmap font data.
- [x] `tools/fetch_glucose_sample.py` — **Clean:** Yes · **Current:** Not live-tested. Local helper reviewed for structure; no account request was made during this review.
- [x] `tools/generate_glyph_atlas.py` — **Clean:** Yes · **Current:** Yes. Regenerates atlas, metadata, viewing sheet and firmware sprites.
- [x] `tools/generate_oled_previews.py` — **Clean:** Review · **Current:** Review. Glucose preview casing differs from firmware; startup is an illustrative fixed frame.
- [x] `tools/generate_trend_atlas.py` — **Clean:** Yes · **Current:** Yes. Regenerates arrow sheets and checks pixel symmetry.
