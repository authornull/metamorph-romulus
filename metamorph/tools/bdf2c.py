"""Convert a BDF bitmap font (ASCII 32-126) to a C table for ui/font.h.

  python bdf2c.py FONT.bdf NAME > ../firmware/ui/fonts/NAME.c
  python bdf2c.py FONT.bdf --preview "TEXT"

Used for PixelFonts by mcer12 (MIT licence; https://github.com/mcer12/PixelFonts).
The licence notice is copied into every generated file.
"""
import sys

LICENCE = """/* Generated from {src} by tools/bdf2c.py.
 * PixelFonts, Copyright (c) 2026 mcer12, MIT License:
 * https://github.com/mcer12/PixelFonts/blob/main/LICENSE
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to
 * deal in the Software without restriction, including without limitation the
 * rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
 * sell copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions: The above
 * copyright notice and this permission notice shall be included in all copies
 * or substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS",
 * WITHOUT WARRANTY OF ANY KIND. */"""


def parse(path):
    glyphs, ascent, descent = {}, 0, 0
    lines = iter(open(path, encoding='ascii', errors='replace').read().splitlines())
    for line in lines:
        if line.startswith('FONT_ASCENT'):
            ascent = int(line.split()[1])
        elif line.startswith('FONT_DESCENT'):
            descent = int(line.split()[1])
        elif line.startswith('STARTCHAR'):
            g = {}
            for line in lines:
                key, *val = line.split()
                if key == 'ENCODING':
                    g['code'] = int(val[0])
                elif key == 'DWIDTH':
                    g['advance'] = int(val[0])
                elif key == 'BBX':
                    g['w'], g['h'], g['x'], g['y'] = map(int, val)
                elif key == 'BITMAP':
                    rows = []
                    for line in lines:
                        if line == 'ENDCHAR':
                            break
                        bits = int(line, 16)
                        width = len(line) * 4
                        rows.append([(bits >> (width - 1 - i)) & 1 for i in range(g['w'])])
                    g['rows'] = rows
                    break
            if 32 <= g.get('code', -1) <= 126:
                glyphs[g['code']] = g
    return glyphs, ascent, descent


def preview(glyphs, ascent, descent, text):
    height = ascent + descent
    canvas = [[' '] * (sum(glyphs[ord(c)]['advance'] for c in text) + 1) for _ in range(height)]
    x = 0
    for c in text:
        g = glyphs[ord(c)]
        top = ascent - g['y'] - g['h']
        for r, row in enumerate(g['rows']):
            for i, bit in enumerate(row):
                if bit and 0 <= top + r < height:
                    canvas[top + r][x + g['x'] + i] = '#'
        x += g['advance']
    print('\n'.join(''.join(r) for r in canvas))


def emit(glyphs, ascent, descent, name, src):
    data, table = [], []
    for code in range(32, 127):
        g = glyphs.get(code) or glyphs[32]
        table.append((len(data), g['w'], g['h'], g['x'], g['y'], g['advance']))
        for row in g['rows']:
            for byte in range(0, max(1, g['w']), 8):
                v = 0
                for i in range(8):
                    if byte + i < g['w'] and row[byte + i]:
                        v |= 0x80 >> i
                data.append(v)
    print(LICENCE.format(src=src))
    print('#include "ui/font.h"\n')
    print(f'static const uint8_t {name}_bitmap[] = {{')
    for i in range(0, len(data), 16):
        print('    ' + ', '.join(f'0x{v:02x}' for v in data[i:i + 16]) + ',')
    print('};\n')
    print(f'static const font_glyph {name}_glyphs[95] = {{')
    for code, (off, w, h, x, y, adv) in zip(range(32, 127), table):
        ch = chr(code).replace('\\', '\\\\').replace("'", "\\'")
        print(f"    {{{off}, {w}, {h}, {x}, {y}, {adv}}},  /* '{ch}' */")
    print('};\n')
    print(f'const font {name} = {{{ascent}, {descent}, {name}_glyphs, {name}_bitmap}};')


if __name__ == '__main__':
    path, arg = sys.argv[1], sys.argv[2]
    glyphs, ascent, descent = parse(path)
    if arg == '--preview':
        preview(glyphs, ascent, descent, sys.argv[3])
    else:
        emit(glyphs, ascent, descent, arg, path.replace('\\', '/').split('/')[-1])
