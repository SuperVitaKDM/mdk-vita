#!/usr/bin/env python3
"""Draws the plain pictures MDK Vita is installed with: its own lettering, nothing of the game's.
The game's setup replaces them with ones from the player's own files (src/vita/Artwork.h).

    python3 vita/make_plain.py <a heavy .ttf> vita/sce_sys
"""
import sys
from PIL import Image, ImageDraw, ImageFont

PAPER, INK, RED, K = (8, 8, 10), (245, 245, 245), (240, 84, 60), 3


def art(font, w, h, size):
    im = Image.new("RGB", (w * K, h * K), PAPER)
    d = ImageDraw.Draw(im)
    x, y, s = w * K / 2, h * K / 2 - size * K * .16, size * K
    d.text((x, y), "MDK", font=ImageFont.truetype(font, s), fill=INK, anchor="mm")
    d.text((x, y + s * .72), "VITA", font=ImageFont.truetype(font, int(s * .3)), fill=RED, anchor="mm")
    return im.resize((w, h), Image.LANCZOS).quantize(256)


font, out = sys.argv[1:]
art(font, 128, 128, 46).save(out + "/icon0.png")
art(font, 960, 544, 180).save(out + "/pic0.png")
art(font, 840, 500, 165).save(out + "/livearea/contents/bg0.png")
