"""Draws the speedometer's "km/h" label (the game's dial has "mph" painted into its picture) and writes it as
coverage values for units.cpp: units_label.py [preview.png]"""
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

W, H, K = 40, 12, 16      # the label's box in the dial's 128 x 128 picture, supersampling
OUT = os.path.join(os.path.dirname(__file__), '..', 'plugin', 'src', 'units_label.h')
T = 1.9                   # stroke width


def build():
    im = Image.new('L', (W * K, H * K), 0)
    d = ImageDraw.Draw(im)
    base, xh, top = 8.6, 3.0, 1.2   # baseline, x-height line, ascender line

    def poly(*pts):   # slanted to the right like the game's letters
        d.polygon([((x + (base - y) * 0.28) * K, y * K) for x, y in pts], fill=255)

    def bar(x, y0, y1, w=T): poly((x, y0), (x + w, y0), (x + w, y1), (x, y1))
    def hbar(x0, x1, y, h=1.5): poly((x0, y), (x1, y), (x1, y + h), (x0, y + h))
    # k
    bar(1.6, top, base)
    poly((3.3, 5.2), (6.3, xh), (8.6, xh), (5.0, 5.9))
    poly((3.9, 5.3), (5.9, 4.9), (8.7, base), (6.3, base))
    # m
    x = 10.2
    hbar(x, x + 9.6, xh)
    for i in range(3):
        bar(x + i * 4.1, xh, base)
    # /
    poly((21.6, base + 0.9), (23.2, base + 0.9), (25.6, top), (24.0, top))
    # h
    x = 27.0
    bar(x, top, base)
    hbar(x, x + 6.2, xh)
    bar(x + 4.6, xh, base)
    line = im.filter(ImageFilter.MaxFilter(2 * K + 1))   # a one pixel black outline
    return im.resize((W, H), Image.BOX), ImageChops.lighter(line, im).resize((W, H), Image.BOX)


def main():
    fill, line = build()
    with open(OUT, 'w', newline='\r\n') as f:
        f.write('// Made by tools\\units_label.py: the "km/h" label, letters and letters + outline (coverage 0-255).\n#pragma once\n#include <cstdint>\n')
        f.write('constexpr int kLabelW = %d, kLabelH = %d;\n' % (W, H))
        for name, im in (('kLabelFill', fill), ('kLabelLine', line)):
            f.write('constexpr uint8_t %s[kLabelH][kLabelW] = {\n' % name)
            for y in range(H):
                f.write('    {' + ','.join(str(im.getpixel((x, y))) for x in range(W)) + '},\n')
            f.write('};\n')
    if len(sys.argv) > 1:
        out = Image.new('RGB', (W, H), (90, 90, 90))
        for y in range(H):
            for x in range(W):
                a, c = line.getpixel((x, y)) / 255, fill.getpixel((x, y)) / 255
                out.putpixel((x, y), tuple(int(90 * (1 - a) + a * v * c) for v in (0xC0, 0x6E, 0x04)))
        out.resize((W * 14, H * 14), 0).save(sys.argv[1])


if __name__ == '__main__':
    main()
