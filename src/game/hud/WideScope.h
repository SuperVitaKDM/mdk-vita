#pragma once

#include <memory>
#include <utility>

namespace Mdk::Formats
{
    class Bni;
    class Palette;
    struct Texture;
}

namespace Mdk::Game::Hud
{
    // The sniper screen's sides on a wide display (not in the original, Options > Display turns it off):
    // the 640x480 frame's own ribs carried on past its left and right edges. The ribs are circles around
    // (320, 350), so a place outside takes the pixel at the same radius, turned back into the picture
    // along its circle; the bottom corner mirrors the frame's. The right side is the left one mirrored,
    // with the frame's strut under the ammo dial too, over the rubble under the health. Made from the game's image when a level
    // loads: no art of its own.
    struct WideScope
    {
        // Columns added on each side: a 16:9 screen shows 104.
        static constexpr int Width = 107;
        // The frame's last columns the right side is drawn over (colour 0 leaves them as they are).
        static constexpr int Overlap = 72;

        // Off: black sides, as mdk-sdl.
        inline static bool On = true;

        // The left and the right side, in the frame's colours.
        static std::pair<std::shared_ptr<Formats::Texture>, std::shared_ptr<Formats::Texture>> Sides(
            const Formats::Bni& sprites, const Formats::Palette& palette);
    };
}
