#if defined(__vita__) || defined(MDK_VITA_TEST)

#include "vita/Artwork.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>

#include <miniz.h>

#include "formats/Flc.h"

#if defined(__vita__)
#include <psp2/io/stat.h>
#else
#include <sys/stat.h>
#endif

namespace Mdk::VitaApp
{
    namespace
    {
        // MDK_TITLE_ID comes from vita/CMakeLists.txt.
#if !defined(MDK_TITLE_ID)
#define MDK_TITLE_ID "MDKR00001"
#endif
        #if defined(__vita__)
        const std::string Shown = "ur0:appmeta/" MDK_TITLE_ID;
        const std::string Icon = "app0:sce_sys/icon0.png";
#else
        const std::string Icon = "/tmp/app0icon.png";
        const std::string Shown = "/tmp/appmeta";
#endif

        using Bytes = std::vector<unsigned char>;

        Bytes Read(const std::string& path)
        {
            Bytes bytes;
            if (auto* f = std::fopen(path.c_str(), "rb"))
            {
                std::array<unsigned char, 4096> part;
                size_t count;
                while ((count = std::fread(part.data(), 1, part.size(), f)) > 0)
                {
                    bytes.insert(bytes.end(), part.begin(), part.begin() + count);
                }

                std::fclose(f);
            }

            return bytes;
        }

        bool Write(const std::string& path, const Bytes& bytes)
        {
            auto* f = std::fopen(path.c_str(), "wb");
            if (f == nullptr)
            {
                return false;
            }

            const bool written = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
            return std::fclose(f) == 0 && written;
        }

        // The bubble that's on: its size and checksum; empty when it can't be read.
        Bytes Mark()
        {
            const auto icon = Read(Shown + "/icon0.png");
            if (icon.empty())
            {
                return {};
            }

            char text[40];
            const int length = std::snprintf(text, sizeof(text), "%u %08x\n", static_cast<unsigned>(icon.size()),
                static_cast<unsigned>(mz_crc32(MZ_CRC32_INIT, icon.data(), icon.size())));
            return Bytes(text, text + length);
        }

        // The bubble's folder can be written to (unsafe homebrew is allowed).
        bool Open()
        {
            const auto test = Shown + "/mdk.tmp";
            const bool open = Write(test, {'0'});
            std::remove(test.c_str());
            return open;
        }

        // When this app was installed.
        Bytes Installed()
        {
            std::string text = "unknown";
#if defined(__vita__)
            SceIoStat info{};
            if (sceIoGetstat(Icon.c_str(), &info) >= 0)
            {
                const auto& t = info.st_mtime;
                text.clear();
                for (const int part : {static_cast<int>(t.year), static_cast<int>(t.month), static_cast<int>(t.day),
                    static_cast<int>(t.hour), static_cast<int>(t.minute), static_cast<int>(t.second)})
                {
                    text += std::to_string(part) + " ";
                }
            }
#else
            struct stat info{};
            if (stat(Icon.c_str(), &info) == 0)
            {
                text = std::to_string(static_cast<long long>(info.st_mtime));
            }
#endif
            text += "\n";
            return Bytes(text.begin(), text.end());
        }

        std::string Line(const Bytes& text, int which)
        {
            auto from = text.begin();
            for (; which > 0 && from != text.end(); which--)
            {
                from = std::find(from, text.end(), '\n');
                from += from != text.end();
            }

            return std::string(from, std::find(from, text.end(), '\n'));
        }

        const Bytes Kept{'p', 'l', 'a', 'i', 'n', '\n'};

        // A picture of RGB floats.
        struct Picture
        {
            int Width = 0, Height = 0;
            std::vector<float> Rgb;
        };

        // Catmull-Rom.
        float Cubic(float x)
        {
            x = std::fabs(x);
            return x < 1.f ? 1.f + x * x * (1.5f * x - 2.5f) : (x < 2.f ? 2.f + x * (-4.f + x * (2.5f - 0.5f * x)) : 0.f);
        }

        // One side of a resize: `count` places from start on, step apart; axis 0 across, 1 down.
        Picture Stretch(const Picture& from, int axis, float start, float step, int count)
        {
            Picture to{axis == 0 ? count : from.Width, axis == 0 ? from.Height : count, {}};
            to.Rgb.resize(static_cast<size_t>(to.Width) * to.Height * 3);
            const int length = axis == 0 ? from.Width : from.Height;
            const float wide = std::max(step, 1.f);
            for (int i = 0; i < count; i++)
            {
                const float centre = start + (static_cast<float>(i) + 0.5f) * step - 0.5f;
                const int first = static_cast<int>(std::ceil(centre - 2.f * wide)), last = static_cast<int>(std::floor(centre + 2.f * wide));
                float sum = 0.f;
                for (int k = first; k <= last; k++)
                {
                    sum += Cubic((static_cast<float>(k) - centre) / wide);
                }

                for (int k = first; k <= last; k++)
                {
                    const float share = Cubic((static_cast<float>(k) - centre) / wide) / sum;
                    const int at = std::clamp(k, 0, length - 1);
                    const int lines = axis == 0 ? to.Height : to.Width;
                    for (int j = 0; j < lines; j++)
                    {
                        const auto* source = &from.Rgb[static_cast<size_t>(axis == 0 ? j * from.Width + at : at * from.Width + j) * 3];
                        auto* target = &to.Rgb[static_cast<size_t>(axis == 0 ? j * to.Width + i : i * to.Width + j) * 3];
                        for (int c = 0; c < 3; c++)
                        {
                            target[c] += source[c] * share;
                        }
                    }
                }
            }

            return to;
        }

        // A box of the frame made to cover width x height, its middle kept.
        Picture Fit(const Picture& frame, float left, float top, float right, float bottom, int width, int height)
        {
            const float step = std::min((right - left) / static_cast<float>(width), (bottom - top) / static_cast<float>(height));
            const auto across = Stretch(frame, 0, (left + right - step * static_cast<float>(width)) * 0.5f, step, width);
            return Stretch(across, 1, (top + bottom - step * static_cast<float>(height)) * 0.5f, step, height);
        }

        void Chunk(Bytes& png, const char* type, const Bytes& data)
        {
            const auto number = [&](std::uint32_t v)
            {
                for (int shift = 24; shift >= 0; shift -= 8)
                {
                    png.push_back(static_cast<unsigned char>(v >> shift));
                }
            };
            number(static_cast<std::uint32_t>(data.size()));
            const auto start = png.size();
            png.insert(png.end(), type, type + 4);
            png.insert(png.end(), data.begin(), data.end());
            number(static_cast<std::uint32_t>(mz_crc32(MZ_CRC32_INIT, png.data() + start, png.size() - start)));
        }

        // In the movie's own 256 colours, their errors spread (Floyd-Steinberg).
        Bytes Png(Picture picture, const std::array<byte, 768>& palette)
        {
            constexpr int Bits = 6;
            std::vector<short> nearest(static_cast<size_t>(1) << (3 * Bits), -1);
            const auto find = [&](const int* rgb)
            {
                auto& known = nearest[(rgb[0] >> (8 - Bits)) << (2 * Bits) | (rgb[1] >> (8 - Bits)) << Bits | rgb[2] >> (8 - Bits)];
                if (known < 0)
                {
                    int best = 1 << 30;
                    for (int i = 0; i < 256; i++)
                    {
                        const int r = palette[i * 3] - rgb[0], g = palette[i * 3 + 1] - rgb[1], b = palette[i * 3 + 2] - rgb[2];
                        const int far = 2 * r * r + 4 * g * g + b * b;
                        if (far < best)
                        {
                            best = far;
                            known = static_cast<short>(i);
                        }
                    }
                }

                return static_cast<int>(known);
            };

            const int w = picture.Width, h = picture.Height;
            Bytes rows;
            rows.reserve(static_cast<size_t>(w + 1) * h);
            for (int y = 0; y < h; y++)
            {
                rows.push_back(0);
                for (int x = 0; x < w; x++)
                {
                    auto* pixel = &picture.Rgb[(static_cast<size_t>(y) * w + x) * 3];
                    int rgb[3];
                    for (int c = 0; c < 3; c++)
                    {
                        pixel[c] = std::clamp(pixel[c], 0.f, 255.f);
                        rgb[c] = static_cast<int>(pixel[c] + 0.5f);
                    }

                    const int index = find(rgb);
                    rows.push_back(static_cast<unsigned char>(index));
                    for (int c = 0; c < 3; c++)
                    {
                        const float error = pixel[c] - static_cast<float>(palette[index * 3 + c]);
                        if (x + 1 < w) pixel[3 + c] += error * (7.f / 16.f);
                        if (y + 1 < h)
                        {
                            if (x > 0) pixel[(w - 1) * 3 + c] += error * (3.f / 16.f);
                            pixel[w * 3 + c] += error * (5.f / 16.f);
                            if (x + 1 < w) pixel[(w + 1) * 3 + c] += error * (1.f / 16.f);
                        }
                    }
                }
            }

            auto size = mz_compressBound(static_cast<mz_ulong>(rows.size()));
            Bytes packed(size);
            if (mz_compress(packed.data(), &size, rows.data(), static_cast<mz_ulong>(rows.size())) != MZ_OK)
            {
                return {};
            }

            packed.resize(size);
            Bytes png{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
            const auto part = [](int v, int shift) { return static_cast<unsigned char>(v >> shift); };
            // 8 bits, colours from the palette.
            Chunk(png, "IHDR", {0, 0, part(w, 8), part(w, 0), 0, 0, part(h, 8), part(h, 0), 8, 3, 0, 0, 0});
            Chunk(png, "PLTE", Bytes(palette.begin(), palette.end()));
            Chunk(png, "IDAT", packed);
            Chunk(png, "IEND", {});
            return png;
        }
    }

    Artwork::Artwork(std::string game, std::string notes) : _game(std::move(game)), _notes(std::move(notes))
    {
    }

    bool Artwork::Wanted() const
    {
        return Read(_notes).empty() && !Mark().empty() && Open();
    }

    bool Artwork::Outdated() const
    {
        const auto notes = Read(_notes), shown = Mark();
        return !notes.empty() && notes != Kept && !shown.empty() && Line(notes, 0) != Line(shown, 0) && Open();
    }

    bool Artwork::MayRestart() const { return Line(Read(_notes), 1) != Line(Installed(), 0); }

    void Artwork::Settle(bool made) const
    {
        auto notes = made ? Mark() : Kept;
        if (made)
        {
            const auto installed = Installed();
            notes.insert(notes.end(), installed.begin(), installed.end());
        }

        Write(_notes, notes);
    }

    std::vector<Bytes> Artwork::Make() const
    {
        const auto movie = Formats::Flc::Load(_game + "/MISC/FLIC/MDK12.FLC");
        if (movie == nullptr)
        {
            return {};
        }

        while (movie->NextFrame())
        {
        }

        Picture frame{movie->Width(), movie->Height(), {}};
        frame.Rgb.reserve(movie->Indices.size() * 3);
        for (const auto index : movie->Indices)
        {
            for (int c = 0; c < 3; c++)
            {
                frame.Rgb.push_back(static_cast<float>(movie->Palette[index * 3 + c]));
            }
        }

        const auto w = static_cast<float>(frame.Width), h = static_cast<float>(frame.Height);
        return {
            // Kurt on the logo, inside the round bubble.
            Png(Fit(frame, 146.f, 30.f, 454.f, 338.f, 128, 128), movie->Palette),
            Png(Fit(frame, 0.f, 0.f, w, h, 960, 544), movie->Palette),
            Png(Fit(frame, 0.f, 0.f, w, h, 840, 500), movie->Palette),
        };
    }

    bool Artwork::Install() const
    {
        std::vector<Bytes> pictures;
        try
        {
            pictures = Make();
        }
        catch (const std::exception&)
        {
            return false;
        }

        if (pictures.size() != 3 || std::any_of(pictures.begin(), pictures.end(), [](const auto& p) { return p.empty(); }))
        {
            return false;
        }

#if defined(__vita__)
        sceIoMkdir((Shown + "/livearea").c_str(), 0777);
        sceIoMkdir((Shown + "/livearea/contents").c_str(), 0777);
#endif
        const char* names[] = {"/icon0.png", "/pic0.png", "/livearea/contents/bg0.png"};
        Bytes before[3];
        for (int i = 0; i < 3; i++)
        {
            before[i] = Read(Shown + names[i]);
        }

        for (int i = 0; i < 3; i++)
        {
            if (!Write(Shown + names[i], pictures[i]) || Read(Shown + names[i]) != pictures[i])
            {
                // As it was.
                for (int k = 0; k <= i; k++)
                {
                    if (!before[k].empty())
                    {
                        Write(Shown + names[k], before[k]);
                    }
                }

                return false;
            }
        }

        return true;
    }
}

#endif
