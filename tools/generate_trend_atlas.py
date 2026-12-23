#!/usr/bin/env python3
"""Generate transparent OLED trend sprites and a labeled, enlarged preview."""
from pathlib import Path
import struct
import zlib
from generate_oled_previews import FONT

ROOT = Path(__file__).resolve().parent.parent
TILE_W, TILE_H = 20, 20


def line(pixels, x0, y0, x1, y1):
    steep = abs(y1-y0) > abs(x1-x0)
    if steep:
        x0, y0, x1, y1 = y0, x0, y1, x1
    if x0 > x1:
        x0, x1, y0, y1 = x1, x0, y1, y0
    dx, dy = x1-x0, abs(y1-y0)
    error, step, y = dx//2, 1 if y0 < y1 else -1, y0
    for x in range(x0, x1+1):
        pixels.add((y, x) if steep else (x, y))
        error -= dy
        if error < 0:
            y += step
            error += dx


def sprite(trend):
    pixels = set()
    diagonal = trend in (2, 4)

    def transform(x, y, mirror):
        if mirror:
            x, y = (17-y, 17-x) if diagonal else (x, 17-y)
        if trend == 5:
            x, y = y, 17-x
        elif trend in (1, 2):
            x, y = 17-y, x
        return x, y

    def stroke(x0, y0, x1, y1, mirror=False):
        x0, y0 = transform(x0, y0, mirror)
        x1, y1 = transform(x1, y1, mirror)
        line(pixels, x0, y0, x1, y1)

    if diagonal:
        stroke(2,15,15,2)
        stroke(3,13,14,2)
        stroke(3,13,14,2,True)
        stroke(2,14,2,14)
        stroke(2,14,2,14,True)
        for mirror in (False, True):
            stroke(9,2,15,2,mirror)
            stroke(9,3,15,3,mirror)
    else:
        stroke(1,8,16,8)
        stroke(1,9,16,9)
        for mirror in (False, True):
            stroke(10,2,16,8,mirror)
            stroke(10,3,16,9,mirror)

    if trend == 3:
        reflection = lambda x, y: (x, 17-y)
    elif trend in (1, 5):
        reflection = lambda x, y: (17-x, y)
    elif trend == 4:
        reflection = lambda x, y: (17-y, 17-x)
    else:
        reflection = lambda x, y: (y, x)
    assert pixels == {reflection(x, y) for x, y in pixels}, 'Arrow must be symmetric'
    return {(x+1, y+1) for x, y in pixels}


def png(path, width, height, rgba):
    def chunk(kind, data):
        return struct.pack('>I', len(data))+kind+data+struct.pack('>I', zlib.crc32(kind+data)&0xffffffff)
    raw = b''.join(b'\0'+rgba[y*width*4:(y+1)*width*4] for y in range(height))
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0))+chunk(b'IDAT', zlib.compress(raw, 9))+chunk(b'IEND', b''))


def main():
    out = ROOT/'docs'/'previews'
    out.mkdir(parents=True, exist_ok=True)
    width, height = TILE_W*5, TILE_H
    atlas = bytearray(width*height*4)
    for col, trend in enumerate((5, 4, 3, 2, 1)):
        for x, y in sprite(trend):
            i = (y*width+col*TILE_W+x)*4
            atlas[i:i+4] = bytes((255, 255, 255, 255))
    png(out/'trend_arrows_atlas.png', width, height, atlas)

    # Labels and dark backing are only present in the viewing copy.
    scale, pw, ph = 4, 170, 34
    preview = bytearray(bytes((18, 22, 28, 255))*(pw*ph))
    def pixel(x, y, color):
        if 0 <= x < pw and 0 <= y < ph:
            i = (y*pw+x)*4
            preview[i:i+4] = bytes((*color, 255))
    def label(text, x, y):
        for ch in text:
            for yy, bits in enumerate(FONT.get(ch, FONT[' '])):
                for xx in range(5):
                    if bits & (1 << (4-xx)):
                        pixel(x+xx, y+yy, (155, 180, 200))
            x += 6
    for col, (trend, name) in enumerate(zip((5, 4, 3, 2, 1), ('UP','NE','RIGHT','SE','DOWN'))):
        label(name, col*34+(34-(len(name)*6-1))//2, 25)
        for x, y in sprite(trend):
            pixel(col*34+7+x, 3+y, (255, 255, 255))
    enlarged = bytearray()
    for y in range(ph):
        row = b''.join(preview[(y*pw+x)*4:(y*pw+x+1)*4]*scale for x in range(pw))
        enlarged.extend(row*scale)
    png(out/'trend_arrows_preview.png', pw*scale, ph*scale, enlarged)


if __name__ == '__main__':
    main()
