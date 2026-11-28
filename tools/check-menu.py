#!/usr/bin/env python3
"""Check a completed kaiseki menu view against its generated glyph assets."""

import argparse
import re
from pathlib import Path

from PIL import Image


def blend(fg, bg, alpha):
    if alpha == 0:
        return bg
    if alpha == 255:
        return fg
    value = alpha * fg + (255 - alpha) * bg
    high, low = value >> 8, value & 255
    return high + (1 if high + low >= 255 else 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture")
    parser.add_argument("--assets", required=True)
    parser.add_argument("--text", required=True)
    args = parser.parse_args()

    actual = Image.open(args.capture).convert("RGB")
    width, height = actual.size
    metrics = (Path(args.assets) / "metrics.lua").read_text()
    scales = [int(value) for value in re.search(
        r"scales\s*=\s*\{([^}]+)\}", metrics).group(1).split(",")]
    scale = max(value for value in scales
                if 1280 * value // 100 <= width and 800 * value // 100 <= height)
    section = metrics.split("[%d] = {" % scale, 1)[1]

    def style(name):
        match = re.search(r"\b%s\s*=\s*\{\s*adv\s*=\s*(\d+),\s*h\s*=\s*(\d+)" %
                          name, section)
        return tuple(map(int, match.groups()))

    advance, glyph_height = style("detail")
    _, small_height = style("sm_info")

    def px(value):
        return value * scale // 100

    origin_x = (width - px(1280)) // 2
    origin_y = (height - px(800)) // 2
    left = origin_x + px(64)
    list_width = px(600)
    text_x = left + list_width + px(48)
    text_y = origin_y + px(152 + 28) + small_height + px(16)

    mismatches = 0
    for index, char in enumerate(args.text):
        if char == " ":
            glyph = Image.new("RGBA", (advance, glyph_height))
        else:
            path = Path(args.assets) / str(scale) / "detail" / (str(ord(char)) + ".png")
            glyph = Image.open(path).convert("RGBA")
        if glyph.size != (advance, glyph_height):
            raise SystemExit("unexpected glyph dimensions: " + str(path))
        for y in range(glyph_height):
            for x in range(advance):
                red, green, blue, alpha = glyph.getpixel((x, y))
                expected = (blend(red, 0, alpha), blend(green, 0, alpha),
                            blend(blue, 0, alpha))
                if actual.getpixel((text_x + index * advance + x, text_y + y)) != expected:
                    mismatches += 1
    if mismatches:
        raise SystemExit("FAIL: %d detail-title pixels differ; view is not complete" %
                         mismatches)

    chevron_x = left + list_width - px(24)
    amber = 0
    for y in range(origin_y + px(152), origin_y + px(736)):
        for x in range(chevron_x, chevron_x + style("sm_info")[0]):
            red, green, blue = actual.getpixel((x, y))
            if red > 200 and 100 < green < 220 and blue < 50:
                amber += 1
    if amber == 0:
        raise SystemExit("FAIL: no amber chevron pixels (RGBA/BGRA mismatch?)")
    print("PASS: completed detail title and amber chevrons: " + args.text)


if __name__ == "__main__":
    main()
