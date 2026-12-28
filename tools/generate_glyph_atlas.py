#!/usr/bin/env python3
"""Generate the OLED character and current weather icon atlas.

Bitmap glyphs are from Adafruit GFX's classic font (BSD license).
See adafruit_gfx_font_license.txt.
"""
from pathlib import Path
import json
from generate_trend_atlas import png

ROOT = Path(__file__).resolve().parent.parent
FONT = {
    'A': '7c1211127c',
    'B': '7f49494936',
    'C': '3e41414122',
    'D': '7f4141413e',
    'E': '7f49494941',
    'F': '7f09090901',
    'G': '3e41415173',
    'H': '7f0808087f',
    'I': '00417f4100',
    'J': '2040413f01',
    'K': '7f08142241',
    'L': '7f40404040',
    'M': '7f021c027f',
    'N': '7f0408107f',
    'O': '3e4141413e',
    'P': '7f09090906',
    'Q': '3e4151215e',
    'R': '7f09192946',
    'S': '2649494932',
    'T': '03017f0103',
    'U': '3f4040403f',
    'V': '1f2040201f',
    'W': '3f4038403f',
    'X': '6314081463',
    'Y': '0304780403',
    'Z': '6159494d43',
    'a': '2054547840',
    'b': '7f28444438',
    'c': '3844444428',
    'd': '384444287f',
    'e': '3854545418',
    'f': '00087e0902',
    'g': '18a4a49c78',
    'h': '7f08040478',
    'i': '00447d4000',
    'j': '2040403d00',
    'k': '7f10284400',
    'l': '00417f4000',
    'm': '7c04780478',
    'n': '7c08040478',
    'o': '3844444438',
    'p': 'fc18242418',
    'q': '18242418fc',
    'r': '7c08040408',
    's': '4854545424',
    't': '04043f4424',
    'u': '3c4040207c',
    'v': '1c2040201c',
    'w': '3c4030403c',
    'x': '4428102844',
    'y': '4c9090907c',
    'z': '4464544c44',
    '0': '3e5149453e',
    '1': '00427f4000',
    '2': '7249494946',
    '3': '2141494d33',
    '4': '1814127f10',
    '5': '2745454539',
    '6': '3c4a494931',
    '7': '4121110907',
    '8': '3649494936',
    '9': '464949291e',
    '.': '0000606000',
    ':': '0000140000',
}

def glyph(char, scale=1):
    """Match Adafruit GFX text scaling by expanding each source pixel."""
    if scale not in (1, 2, 3):
        raise ValueError('Scale must be 1, 2 or 3')
    base = small_glyph(char)
    return {(x*scale+dx,y*scale+dy) for x,y in base
            for dx in range(scale) for dy in range(scale)}


def small_glyph(char):
    return {(x,y) for x, column in enumerate(bytes.fromhex(FONT[char]))
            for y in range(8) if column & (1 << y)}


def segment(points, x0, y0, x1, y1):
    # Weather strokes follow horizontal, vertical or diagonal pixel lines.
    steps = max(abs(x1-x0), abs(y1-y0))
    if not steps:
        points.add((x0,y0))
        return
    for i in range(steps+1):
        points.add((x0+(x1-x0)*i//steps, y0+(y1-y0)*i//steps))


def disk(cx, cy, radius):
    return {(x,y) for x in range(cx-radius,cx+radius+1)
            for y in range(cy-radius,cy+radius+1)
            if (x-cx)**2+(y-cy)**2 <= radius**2}


def sun(cx=9, cy=9, radius=4, inner=6, outer=9):
    points = disk(cx,cy,radius)
    for dx,dy in ((1,0),(-1,0),(0,1),(0,-1),(1,1),(1,-1),(-1,1),(-1,-1)):
        start = inner if not (dx and dy) else max(radius, inner-1)
        end = outer if not (dx and dy) else max(start, outer-2)
        segment(points,cx+dx*start,cy+dy*start,cx+dx*end,cy+dy*end)
    return points


def cloud():
    return disk(5,9,3) | disk(10,7,4) | disk(14,9,3)


# Open-Meteo WMO codes and short labels for the viewing sheet.
WEATHER_CODES = {
    0: ('sun','CLEAR SKY'),
    1: ('mainly_clear','MAINLY CLEAR'),
    2: ('partly_cloudy','PARTLY CLOUDY'),
    3: ('heavy_cloud','OVERCAST'),
    45: ('fog','FOG'),
    48: ('freezing_fog','RIME FOG'),
    51: ('light_drizzle','LIGHT DRIZZLE'),
    53: ('moderate_drizzle','MOD DRIZZLE'),
    55: ('dense_drizzle','DENSE DRIZZLE'),
    56: ('light_freezing_drizzle','LIGHT FRZ DRZ'),
    57: ('dense_freezing_drizzle','DENSE FRZ DRZ'),
    61: ('light_rain','SLIGHT RAIN'),
    63: ('moderate_rain','MOD RAIN'),
    65: ('heavy_rain','HEAVY RAIN'),
    66: ('light_freezing_rain','LIGHT FRZ RAIN'),
    67: ('heavy_freezing_rain','HEAVY FRZ RAIN'),
    71: ('light_snow','SLIGHT SNOW'),
    73: ('moderate_snow','MOD SNOW'),
    75: ('heavy_snow','HEAVY SNOW'),
    77: ('snow_grains','SNOW GRAINS'),
    80: ('light_rain_shower','LIGHT SHOWERS'),
    81: ('moderate_rain_shower','MOD SHOWERS'),
    82: ('violent_rain_shower','VIOLENT SHOWERS'),
    85: ('light_snow_shower','LIGHT SNOW SHWR'),
    86: ('heavy_snow_shower','HEAVY SNOW SHWR'),
    95: ('thunderstorm','THUNDERSTORM'),
    96: ('thunderstorm_hail','SLIGHT HAIL'),
    97: ('heavy_thunderstorm','HEAVY STORM'),
    99: ('thunderstorm_heavy_hail','HEAVY HAIL'),
}
# Also retain a plain light-cloud sprite for an unknown code.
WEATHER = ('light_cloud',) + tuple(kind for kind, _ in WEATHER_CODES.values())


def weather(kind):
    if kind == 'sun':
        return sun()
    silhouette = cloud()
    outline = {(x,y) for x,y in silhouette
               if any((x+dx,y+dy) not in silhouette
                      for dx,dy in ((1,0),(-1,0),(0,1),(0,-1)))}
    light = kind in ('light_cloud','partly_cloudy','fog','freezing_fog') or 'drizzle' in kind
    body = outline | {(x,y) for x,y in silhouette-outline if (x+y)%2 == 0} if light else set(silhouette)

    def ice(x,y):
        segment(body,x-1,y,x+1,y)
        segment(body,x,y-1,x,y+1)

    if kind == 'mainly_clear':
        # Keep the standard cloud silhouette, with the sun behind it.
        body = (outline | {(x,y) for x,y in silhouette-outline if (x+y)%2 == 0}
                | (sun(4,3,2,3,3)-silhouette))
    elif kind == 'partly_cloudy':
        body |= sun(5,4,2,3,4)-silhouette
    elif kind in ('fog','freezing_fog'):
        for y,left,right in ((14,3,16),(16,5,18),(18,2,14)):
            segment(body,left,y,right,y)
        if kind == 'freezing_fog':
            ice(17,17)
    elif 'drizzle' in kind:
        count = 2 if kind.startswith('light') else 3 if kind.startswith('moderate') else 4
        for x in (4,8,12,16)[:count]:
            body.add((x,14))
            if count >= 3:
                body.add((x-1,16))
        if 'freezing' in kind:
            ice(18,17)
    elif 'rain' in kind.split('_'):
        count = 2 if kind.startswith('light') else 3 if kind.startswith('moderate') else 4
        for x in (4,8,12,16)[:count]:
            segment(body,x,14,x-2,16)
            if count == 4:
                segment(body,x-2,16,x-3,17)
        if 'freezing' in kind:
            ice(18,17)
        if 'shower' in kind:
            body.update(((5,18),(11,18)))
    elif 'snow' in kind:
        if kind == 'snow_grains':
            body.update((x,y) for x in (4,5,9,10,14,15) for y in (15,16))
        else:
            count = 1 if kind.startswith('light') else 2 if kind.startswith('moderate') else 3
            for x in (4,10,16)[:count]:
                ice(x,16)
                if count == 3:
                    body.update(((x-1,15),(x+1,17)))
            if 'shower' in kind:
                body.update(((7,19),(13,19)))
    elif 'thunderstorm' in kind:
        bolt = ((11,11,14),(10,12,13),(9,13,12),(8,14,11),
                (10,15,12),(10,16,11),(9,17,10),(8,18,9),(8,19,8))
        body.update((x,y) for left,y,right in bolt for x in range(left,right+1))
        if kind == 'heavy_thunderstorm':
            segment(body,5,14,3,17)
            segment(body,16,14,14,17)
        if 'hail' in kind:
            body.update(((3,15),(4,15),(3,16),(4,16)))
            if 'heavy' in kind:
                body.update(((15,15),(16,15),(15,16),(16,16),(4,18),(5,18)))
    return body


def write_firmware_sprites():
    """Export the same 20x20 weather pixels in Adafruit GFX bitmap format."""
    path = ROOT/'firmware'/'weather_glucose_display'/'weather_sprites.h'
    lines = ['// Generated by tools/generate_glyph_atlas.py. Do not edit.',
             '#pragma once', '#include <Arduino.h>', '',
             'enum WeatherIcon : uint8_t {']
    lines.extend(f'  WEATHER_ICON_{kind.upper()},' for kind in WEATHER)
    lines.extend(['  WEATHER_ICON_COUNT', '};', '',
                  'static const uint8_t WEATHER_SPRITES[WEATHER_ICON_COUNT][60] PROGMEM = {'])
    for kind in WEATHER:
        points = weather(kind)
        rows = [sum(0x80 >> (x % 8) for x in range(byte*8, min(byte*8+8,20))
                    if (x,y) in points) for y in range(20) for byte in range(3)]
        lines.append(f'  {{ // {kind}')
        for i in range(0,60,12):
            lines.append('    '+', '.join(f'0x{value:02x}' for value in rows[i:i+12])+',')
        lines.append('  },')
    lines.extend(['};', '', 'inline WeatherIcon weatherIconForCode(int code) {', '  switch (code) {'])
    for code, (kind, _) in WEATHER_CODES.items():
        lines.append(f'    case {code}: return WEATHER_ICON_{kind.upper()};')
    lines.extend(['    default: return WEATHER_ICON_LIGHT_CLOUD;', '  }', '}'])
    path.write_text('\n'.join(lines)+'\n')


def main():
    out = ROOT/'docs'/'generated'/'atlases'
    out.mkdir(parents=True, exist_ok=True)
    chars = list(FONT)
    width, height = 288, 252
    rgba = bytearray(width*height*4)
    metadata = {'width': width, 'height': height, 'characters': {}, 'weather': {}, 'weather_codes': {}}

    def paste(points, x, y):
        for px, py in points:
            assert 0 <= x+px < width and 0 <= y+py < height
            i = ((y+py)*width+x+px)*4
            rgba[i:i+4] = bytes((255,255,255,255))

    for scale in (1,2,3):
        entries = metadata['characters'][str(scale)] = {}
        top = {1:0, 2:32, 3:96}[scale]
        for index, char in enumerate(chars):
            x, y = index % 16 * 6*scale, top + index // 16 * 8*scale
            paste(glyph(char,scale), x, y)
            entries[char] = [x,y,6*scale,8*scale]
    for index, kind in enumerate(WEATHER):
        x, y = index%14*20, 192+index//14*20
        paste(weather(kind), x, y)
        metadata['weather'][kind] = [x,y,20,20]
    metadata['weather_codes'] = {str(code): kind for code, (kind, _) in WEATHER_CODES.items()}
    png(out/'glyph_weather_atlas.png', width, height, rgba)
    (out/'glyph_weather_atlas.json').write_text(json.dumps(metadata, indent=2)+'\n')
    write_firmware_sprites()

    # Enlarge a labeled viewing sheet without smoothing the pixel edges.
    pw, ph, scale = 360, 600, 2
    preview = bytearray(bytes((18,22,28,255))*(pw*ph))
    def pixel(x, y, color=(255,255,255,255)):
        if 0 <= x < pw and 0 <= y < ph:
            i = (y*pw+x)*4
            preview[i:i+4] = bytes(color)

    def label(text, x, y):
        for c in text.upper():
            if c in FONT:
                for dx,dy in small_glyph(c):
                    pixel(x+dx,y+dy,(155,180,200,255))
            x += 6

    top = 0
    for scale_factor in (1,2,3):
        label(str(scale_factor)+'X TEXT', 3, top)
        left = (pw-16*6*scale_factor)//2
        for index,char in enumerate(chars):
            x,y = left+index%16*6*scale_factor, top+9+index//16*8*scale_factor
            for dx,dy in glyph(char,scale_factor):
                pixel(x+dx,y+dy)
        top += 4*8*scale_factor+12
    label('WEATHER',3,top)
    viewing_icons = list(WEATHER_CODES.items()) + [(-1, ('light_cloud', 'LIGHT CLOUD'))]
    for index, (code, (kind, name)) in enumerate(viewing_icons):
        x,y = index%3*120, top+10+index//3*35
        for dx,dy in weather(kind):
            pixel(x+50+dx,y+dy)
        title = str(code)+' '+name if code >= 0 else name
        label(title,x+(120-(len(title)*6-1))//2,y+22)
    enlarged = bytearray()
    for y in range(ph):
        row = b''.join(preview[(y*pw+x)*4:(y*pw+x+1)*4]*scale for x in range(pw))
        enlarged.extend(row*scale)
    png(out/'glyph_weather_preview.png',pw*scale,ph*scale,enlarged)


if __name__ == '__main__':
    main()
