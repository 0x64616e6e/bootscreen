#!/usr/bin/env python3
"""Compare a VNC capture with the loader frame or its early-rc successor."""

import argparse
import re
import struct
import zlib


def png(path):
    with open(path, "rb") as source:
        data = source.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(path + ": not a PNG")
    pos = 8
    compressed = bytearray()
    header = None
    while pos < len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        kind = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + length]
        pos += length + 12
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            compressed.extend(body)
        elif kind == b"IEND":
            break
    if header is None:
        raise ValueError(path + ": missing IHDR")
    width, height, depth, colour, compression, filtering, interlace = header
    if depth != 8 or colour not in (2, 6) or compression or filtering or interlace:
        raise ValueError(path + ": unsupported PNG format")
    bpp = 4 if colour == 6 else 3
    stride = width * bpp
    raw = zlib.decompress(compressed)
    rows = []
    previous = bytearray(stride)
    at = 0
    for _ in range(height):
        filter_type = raw[at]
        at += 1
        row = bytearray(raw[at:at + stride])
        at += stride
        for i in range(stride):
            left = row[i - bpp] if i >= bpp else 0
            up = previous[i]
            upper_left = previous[i - bpp] if i >= bpp else 0
            if filter_type == 1:
                row[i] = (row[i] + left) & 255
            elif filter_type == 2:
                row[i] = (row[i] + up) & 255
            elif filter_type == 3:
                row[i] = (row[i] + ((left + up) // 2)) & 255
            elif filter_type == 4:
                estimate = left + up - upper_left
                pa, pb, pc = abs(estimate - left), abs(estimate - up), abs(estimate - upper_left)
                predictor = left if pa <= pb and pa <= pc else up if pb <= pc else upper_left
                row[i] = (row[i] + predictor) & 255
            elif filter_type != 0:
                raise ValueError(path + ": unknown PNG filter")
        rows.append(row)
        previous = row
    return width, height, bpp, rows


def metrics(path):
    with open(path) as source:
        text = source.read()
    return {name: int(value) for name, value in re.findall(r"(\w+)\s*=\s*(\d+)", text)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("expected")
    parser.add_argument("actual")
    parser.add_argument("--metrics", required=True)
    parser.add_argument("--early", action="store_true")
    args = parser.parse_args()
    m = metrics(args.metrics)
    ew, eh, ebpp, expected = png(args.expected)
    aw, ah, abpp, actual = png(args.actual)
    if (ew, eh) != (m["w"], m["h"]):
        raise SystemExit("reference and metrics dimensions differ")
    if aw < ew or ah < eh:
        raise SystemExit("capture is smaller than the bootscreen")
    ox, oy = (aw - ew) // 2, (ah - eh) // 2

    def expected_rgb(x, y):
        at = x * ebpp
        return tuple(expected[y][at:at + 3])

    def actual_rgb(x, y):
        at = (x + ox) * abpp
        return tuple(actual[y + oy][at:at + 3])

    mismatches = 0
    icon_mismatches = 0
    ink = (0xE8, 0xE6, 0xDF)
    if args.early:
        # Solid glyphs survive VNC rounding; antialiasing is not stable across
        # the efidrm SETCRTC transition.
        accent = (0xFF, 0xB0, 0x00)
        samples = ((x, y) for y in range(m["row_y"]) for x in range(ew)
                   if expected_rgb(x, y) == accent)
    else:
        samples = ((x, y) for y in range(eh) for x in range(ew))
    for x, y in samples:
        expected_pixel = expected_rgb(x, y)
        actual_pixel = actual_rgb(x, y)
        if args.early:
            different = max(abs(a - b) for a, b in zip(expected_pixel, actual_pixel)) > 2
        else:
            different = expected_pixel != actual_pixel
        if different:
            mismatches += 1
    if args.early:
        off = (0x3A, 0x3D, 0x34)
        for index, colour in ((1, ink), (2, ink), (3, off)):
            strong = 0
            for y in range(m["row_y"], m["row_y"] + m["icon"]):
                for x in range(m["row_x"] + index * (m["icon"] + m["gap"]),
                               m["row_x"] + index * (m["icon"] + m["gap"]) + m["icon"]):
                    if expected_rgb(x, y) == off:
                        strong += 1
                        if actual_rgb(x, y) != colour:
                            mismatches += 1
                            icon_mismatches += 1
            if strong == 0:
                raise SystemExit("reference has no solid pixels for icon %d" % index)
    if mismatches:
        raise SystemExit("FAIL: %d pixels differ, %d in icons (%s)" %
                         (mismatches - icon_mismatches, icon_mismatches, args.actual))
    print("PASS: %s matches %s" % (args.actual, "early-rc metadata frame" if args.early else "loader frame"))


if __name__ == "__main__":
    main()
