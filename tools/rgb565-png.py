#!/usr/bin/env python3
"""Turn a raw RGB565 frame buffer into a PNG: rgb565-png.py in.raw WIDTH HEIGHT out.png"""
import sys

from PIL import Image

raw = open(sys.argv[1], "rb").read()
w, h = int(sys.argv[2]), int(sys.argv[3])
img = Image.frombuffer("RGB", (w, h), raw, "raw", "BGR;16", 0, 1)
img.save(sys.argv[4])
print(sys.argv[4])
