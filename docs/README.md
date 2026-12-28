# Display documentation

[Repository file review checklist](file_review.md)

## OLED pages

The enlarged previews use nearest-neighbour scaling. Native 128×64 images are
in [native previews](generated/previews/native/).

| Page | Preview |
| --- | --- |
| Startup | [Startup](generated/previews/oled/startup_preview.png) |
| 1 | [Time](generated/previews/oled/time_preview.png) |
| 2 | [Weather](generated/previews/oled/weather_preview.png) |
| 3 | [Glucose](generated/previews/oled/glucose_preview.png) |
| 4 | [Glucose detail](generated/previews/oled/glucose_detail_preview.png) |

## Sprite atlases

- [Glyph and weather atlas](generated/atlases/glyph_weather_atlas.png)
- [Glyph and weather viewing sheet](generated/atlases/glyph_weather_preview.png)
- [Glyph and weather coordinates](generated/atlases/glyph_weather_atlas.json)
- [Trend arrow atlas](generated/atlases/trend_arrows_atlas.png)
- [Trend arrow viewing sheet](generated/atlases/trend_arrows_preview.png)

## Wiring

- [ESP32-C6, OLED, onboard LED and page button](generated/wiring/board_wiring.svg)

Regenerate the diagram with `python3 tools/generate_wiring_diagram.py` from the
repository root. It reads pin defaults from
`firmware/weather_glucose_display/display_defaults.h`. The drawing shows logical
connections and GPIO numbers.
