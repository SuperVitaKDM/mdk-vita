#!/usr/bin/env python3
"""Draws the words of the first start's screens into src/vita/SetupText.h.

    python3 vita/make_needs.py <a bold .ttf> <a regular .ttf> > src/vita/SetupText.h

One grey picture, packed: the list, then the titles, then the lines, each a strip of its own.
"""
import sys, zlib
from PIL import Image, ImageDraw, ImageFont

W, LIST, TITLE, LINE = 960, 420, 64, 32
ROWS = [("FALL3D", "the skydives"), ("MISC", "menus and movies"), ("STREAM", "the tunnel slides"),
        ("TRAVERSE", "the levels"), ("libshacccg.suprx", "in ur0:data, for the graphics")]
TITLES = ["What MDK Vita still needs", "Everything is here!", "Setting up...", "Files verified"]
# The first is the button's.
LINES = ["Press X to finish setup",
         "Copy what's missing from your own MDK (Steam or GOG) to ux0:data/MDK.",
         "The README says how to get libshacccg.suprx. Many Vita games use it.",
         "Then open MDK Vita again.   Press X to close.",
         "Makes the bubble and start page from your own files. Your Vita restarts once.",
         "Circle: not now, just play",
         "This takes a few seconds. Then your Vita restarts by itself.",
         "MDK Vita was updated. Putting your bubble back, then restarting..."]
WHITE, GREY = 245, 164


def main(bold, regular):
    font = lambda size, b=True: ImageFont.truetype(bold if b else regular, size)
    im = Image.new("L", (W, LIST + TITLE * len(TITLES) + LINE * len(LINES)), 0)
    d = ImageDraw.Draw(im)
    for i, (name, what) in enumerate(ROWS):
        y = 118 + 58 * i
        d.text((112, y - 3), name, font=font(23), fill=WHITE)
        d.text((112, y + 25), what, font=font(17, False), fill=GREY)
    for i, text in enumerate(TITLES):
        d.text((60, LIST + TITLE * i + 2), text, font=font(38), fill=WHITE)
    for i, text in enumerate(LINES):
        y = LIST + TITLE * len(TITLES) + LINE * i
        if i == 0:
            d.text((230, y + LINE // 2), text, font=font(22), fill=255, anchor="mm")
        else:
            d.text((60, y + 2), text, font=font(19, False), fill=WHITE)
    data = zlib.compress(im.tobytes(), 9)
    body = ",\n".join("        " + ", ".join(str(b) for b in data[i:i + 24]) for i in range(0, len(data), 24))
    print(f"""#pragma once

// Made by vita/make_needs.py: the words of SetupScreen, grey, zlib.
namespace Mdk::VitaApp
{{
    constexpr int TextWidth = {W};
    constexpr int TextList = {LIST};
    constexpr int TextTitle = {TITLE};
    constexpr int TextTitles = {len(TITLES)};
    constexpr int TextLine = {LINE};
    constexpr int TextLines = {len(LINES)};
    constexpr unsigned char SetupText[] = {{
{body}
    }};
}}""")


main(*sys.argv[1:])
