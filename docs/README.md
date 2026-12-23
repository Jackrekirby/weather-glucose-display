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

- [Page button wiring](diagrams/button_wiring.svg)

## Historical concepts

These explorations show earlier design options. The OLED previews above reflect
the current page layouts.

- [Display layouts](concepts/display_layouts.svg)
- [History and forecast layouts](concepts/history_forecast.svg)
- [Startup animations](concepts/startup_animation.svg)
