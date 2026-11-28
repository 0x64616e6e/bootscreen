#!/usr/bin/env python3
"""Require current-stage text in the icon view's designated text band."""

import sys

from PIL import Image


image = Image.open(sys.argv[1]).convert("RGB")
width, height = image.size
text_y = (height - 200) // 2 + 122 + 40 + 22
band = image.crop((0, text_y, width, text_y + 22))
lit = sum(pixel != (0, 0, 0) for pixel in band.get_flattened_data())
if lit < 100:
    raise SystemExit("FAIL: current-stage text is absent (%d lit pixels)" % lit)
print("PASS: current-stage text is present immediately (%d lit pixels)" % lit)
