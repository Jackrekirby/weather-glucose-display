# Display documentation

[Repository file review checklist](file_review.md)

## OLED pages

The enlarged previews use nearest-neighbour scaling. Native 128×64 images are
in [previews/native](previews/native/).

| Page | Preview |
| --- | --- |
| Startup | [Startup](previews/startup_preview.png) |
| 1 | [Time](previews/time_preview.png) |
| 2 | [Weather](previews/weather_preview.png) |
| 3 | [Glucose](previews/glucose_preview.png) |
| 4 | [Glucose detail](previews/glucose_detail_preview.png) |

## Sprite atlases

- [Glyph and weather atlas](atlases/glyph_weather_atlas.png)
- [Glyph and weather viewing sheet](atlases/glyph_weather_preview.png)
- [Glyph and weather coordinates](atlases/glyph_weather_atlas.json)
- [Trend arrow atlas](atlases/trend_arrows_atlas.png)
- [Trend arrow viewing sheet](atlases/trend_arrows_preview.png)

## Wiring

- [ESP32-C6, OLED, onboard LED and page button](diagrams/board_wiring.svg)

Regenerate the diagram with `python3 tools/generate_wiring_diagram.py` from the
repository root. It reads the local `config.h` when available, falling back to
`config.example.h`. The drawing shows logical connections and GPIO numbers.
