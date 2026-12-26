#include "game/hud/WideScope.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "core/DotNet.h"
#include "core/Numerics.h"
#include "formats/Bni.h"
#include "formats/Palette.h"
#include "formats/SniperScreen.h"
#include "formats/Texture.h"

namespace Mdk::Game::Hud
{
    namespace
    {
        using Formats::SniperScreen;

        constexpr int FrameWidth = SniperScreen::ScreenWidth;
        constexpr int FrameHeight = SniperScreen::ScreenHeight;
        constexpr float Pi = 3.14159265f;
        // The frame's system colours.
        constexpr int Colours = 64;

        float Smooth(float t)
        {
            t = std::clamp(t, 0.f, 1.f);
            return t * t * (3.f - 2.f * t);
        }

        // The ribs' edge towards the bottom corners' picture: wavy, so no straight seam shows.
        float Corner(float y, float d, float top, float height)
        {
            return Smooth((y - top + 10.f * std::sin(d / 11.f) + 6.f * std::sin(d / 4.7f + 1.f)) / height);
        }

        class Painter
        {
        public:
            Painter(const Formats::Bni& sprites, const Formats::Palette& palette) : _palette(palette)
            {
                _frame = SniperScreen::Frame(sprites)->Indices;
                auto mask = SniperScreen::Mask(sprites);
                constexpr int Left = 20;
                constexpr int Top = 60;
                for (auto y = 0; y < mask->Height; y++)
                {
                    for (auto x = 0; x < mask->Width; x++)
                    {
                        if (auto index = mask->Indices[y * mask->Width + x])
                        {
                            _frame[(y + Top) * FrameWidth + x + Left] = index;
                        }
                    }
                }

                // The greys and the dark reds; not the lights' colours, nor 0 (not drawn).
                std::array<bool, Colours> seen{};
                for (auto index : _frame)
                {
                    if (index < Colours)
                    {
                        seen[index] = true;
                    }
                }

                for (auto i = 1; i < Colours; i++)
                {
                    auto c = ColourOf(i);
                    auto spread = std::max({c.X, c.Y, c.Z}) - std::min({c.X, c.Y, c.Z});
                    if (seen[i] && (spread < 70.f || (c.X >= c.Y && c.Y >= c.Z && c.X < 130.f)))
                    {
                        _metal.push_back(i);
                    }
                }
            }

            std::shared_ptr<Formats::Texture> Left() const
            {
                auto side = Blank("SNIPERWL", WideScope::Width);
                for (auto y = 0; y < FrameHeight; y++)
                {
                    for (auto x = 0; x < side->Width; x++)
                    {
                        side->Indices[y * side->Width + x] = Nearest(Outside(static_cast<float>(WideScope::Width - x), static_cast<float>(y)), x, y);
                    }
                }

                return side;
            }

            std::shared_ptr<Formats::Texture> Right() const
            {
                auto side = Blank("SNIPERWR", WideScope::Overlap + WideScope::Width);
                for (auto row = 0; row < FrameHeight; row++)
                {
                    auto y = static_cast<float>(row);
                    for (auto x = 0; x < side->Width; x++)
                    {
                        auto d = static_cast<float>(x - WideScope::Overlap + 1);
                        auto& index = side->Indices[row * side->Width + x];
                        if (d > 0.f)
                        {
                            // The frame's top right is in the dark: the ribs come up out of it.
                            auto dark = 0.12f + 0.88f * Smooth(d / 50.f);
                            auto low = Smooth((y - 325.f) / 60.f);
                            index = Nearest(Outside(d, y) * (dark + (1.f - dark) * low), x, row);
                            continue;
                        }

                        // The strut from the ammo dial to the bottom, on the left inside this line.
                        auto inside = -d;
                        auto share = Smooth((2.f + (y - 385.f) * 0.72f - inside) / 9.f);
                        if (share > 0.f)
                        {
                            auto under = At(static_cast<float>(FrameWidth - 1) - inside, y);
                            index = Nearest(under * (1.f - share) + At(inside, y) * share, x, row);
                        }
                    }
                }

                return side;
            }

        private:
            const Formats::Palette& _palette;
            std::vector<byte> _frame;
            std::vector<int> _metal;

            Vector3 ColourOf(int index) const
            {
                const auto* c = &_palette.Rgba[index * 4];
                return Vector3(c[0], c[1], c[2]);
            }

            Vector3 At(float x, float y) const
            {
                auto column = std::clamp(static_cast<int>(std::lround(x)), 0, FrameWidth - 1);
                auto row = std::clamp(static_cast<int>(std::lround(y)), 0, FrameHeight - 1);
                return ColourOf(_frame[row * FrameWidth + column]);
            }

            // The rib a place outside the left edge continues.
            Vector3 Rib(float d, float y) const
            {
                constexpr float X = 320.f;
                constexpr float Y = 350.f;
                auto across = X + d;
                auto up = Y - y;
                auto radius = std::hypot(across, up);
                // None in the top corners, where no rib of the frame reaches.
                auto shown = 1.f - Smooth((radius - 404.f) / 22.f);
                if (shown <= 0.f)
                {
                    return Vector3::Zero();
                }

                auto from = radius - 2.f * std::max(0.f, radius - 425.f) * Smooth(d / 30.f);
                from = from < 322.f ? 644.f - from : from;
                // Angles from straight up: the circle's stretch inside the picture, walked back and forth.
                auto edge = std::asin(std::min(317.f / from, 1.f));
                auto top = from > 352.f ? std::acos(std::min(348.f / from, 1.f)) : 0.f;
                auto stretch = std::max(edge - std::max(top, edge - 44.f * Pi / 180.f), 0.001f);
                auto along = std::fmod(std::abs(std::atan2(across, up) - edge), 2.f * stretch);
                auto angle = edge - (along > stretch ? 2.f * stretch - along : along);
                auto column = X - from * std::sin(angle);
                auto row = Y - from * std::cos(angle);

                // Not the first round camera, the scope or the ammo dial.
                constexpr float Tilt = -6.f * Pi / 180.f;
                auto cx = (column - 161.f) * std::cos(Tilt) + (row - 100.f) * std::sin(Tilt);
                auto cy = (row - 100.f) * std::cos(Tilt) - (column - 161.f) * std::sin(Tilt);
                if ((row >= 288.f && row < 430.f) || cx * cx / (84.f * 84.f) + cy * cy / (54.f * 54.f) <= 1.f)
                {
                    return Vector3::Zero();
                }

                return At(column, row) * shown;
            }

            // A place d columns outside the left edge.
            Vector3 Outside(float d, float y) const
            {
                auto light = (1.f + 0.95f * Smooth(d / 38.f)) * (1.f - 0.42f * Smooth((d - 40.f) / 75.f));
                auto share = Corner(y, d, 436.f, 26.f) * Smooth((95.f - d) / 60.f);
                return (Rib(d, y) * (1.f - share) + At(d * 1.1f + 1.f, y - d * 0.35f) * share) * light;
            }

            static std::shared_ptr<Formats::Texture> Blank(const char* name, int width)
            {
                auto side = std::make_shared<Formats::Texture>();
                side->Name = name;
                side->Width = width;
                side->Height = FrameHeight;
                side->Indices.resize(width * FrameHeight);
                return side;
            }

            // The closest of the frame's colours, dithered as its art is.
            byte Nearest(Vector3 colour, int x, int y) const
            {
                static constexpr std::array<std::array<int, 4>, 4> Order = {{{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}}};
                auto dither = (static_cast<float>(Order[y % 4][x % 4]) / 16.f - 0.47f) * 14.f;
                colour = colour + Vector3(dither, dither, dither);
                auto best = _metal.front();
                auto least = 1e9f;
                for (auto i : _metal)
                {
                    auto off = ColourOf(i) - colour;
                    auto distance = Vector3::Dot(off, off);
                    if (distance < least)
                    {
                        least = distance;
                        best = i;
                    }
                }

                return static_cast<byte>(best);
            }
        };
    }

    std::pair<std::shared_ptr<Formats::Texture>, std::shared_ptr<Formats::Texture>> WideScope::Sides(
        const Formats::Bni& sprites, const Formats::Palette& palette)
    {
        auto painter = Painter(sprites, palette);
        return {painter.Left(), painter.Right()};
    }
}
