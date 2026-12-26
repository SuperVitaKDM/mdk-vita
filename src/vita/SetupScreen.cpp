#if defined(__vita__) || defined(MDK_VITA_TEST)

#include "vita/SetupScreen.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include <miniz.h>

#include "vita/SetupText.h"

#if defined(__vita__)
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#endif

namespace Mdk::VitaApp
{
    namespace
    {
        constexpr std::array<const char*, 5> Names{"FALL3D", "MISC", "STREAM", "TRAVERSE", "libshacccg.suprx"};
        // A few files of each folder: the levels one by one, so half a copy shows.
        constexpr std::array<std::pair<int, const char*>, 9> Files{{
            {0, "FALL3D/FALL3D.BNI"}, {1, "MISC/MDKFONT.FTI"}, {2, "STREAM/STREAM.BNI"},
            {3, "TRAVERSE/LEVEL3/LEVEL3.CMI"}, {3, "TRAVERSE/LEVEL4/LEVEL4.CMI"}, {3, "TRAVERSE/LEVEL5/LEVEL5.CMI"},
            {3, "TRAVERSE/LEVEL6/LEVEL6.CMI"}, {3, "TRAVERSE/LEVEL7/LEVEL7.CMI"}, {3, "TRAVERSE/LEVEL8/LEVEL8.CMI"},
        }};
        constexpr const char* Shaders = "ur0:data/libshacccg.suprx";

        constexpr int Width = TextWidth;
        constexpr int Height = 544;
        constexpr int TitleY = 42;
        constexpr int MarkX = 76;
        constexpr int MarkY = 134;
        constexpr int RowStep = 58;
        constexpr float MarkRadius = 16.f;
        constexpr int FirstLine = 430;
        // The button: its box, and the line under it.
        constexpr int ButtonX = 60, ButtonY = 416, ButtonWidth = 340, ButtonHeight = 46, ButtonRound = 12;
        constexpr int UnderButton = 466;
        // The lines, by their place in SetupText.
        enum Line { Press, Copy, Compiler, Again, Makes, NotNow, Wait, Back };
        constexpr float Paper[3] = {8.f, 8.f, 10.f};
        constexpr float Green[3] = {46.f, 170.f, 98.f};
        constexpr float Red[3] = {240.f, 84.f, 60.f};
        constexpr float White[3] = {255.f, 255.f, 255.f};

        bool Exists(const std::string& path)
        {
            auto* f = std::fopen(path.c_str(), "rb");
            if (f == nullptr)
            {
                return false;
            }

            std::fclose(f);
            return true;
        }

        std::uint32_t Blend(std::uint32_t under, const float* colour, float share)
        {
            std::uint32_t result = 0xFF000000u;
            for (int i = 0; i < 3; i++)
            {
                const auto old = static_cast<float>((under >> (i * 8)) & 0xFF);
                result |= static_cast<std::uint32_t>(old + (colour[i] - old) * share + 0.5f) << (i * 8);
            }

            return result;
        }

        float Edge(float inside) { return std::clamp(inside + 0.5f, 0.f, 1.f); }

        // How far p is from the line a-b.
        float Away(float px, float py, float ax, float ay, float bx, float by)
        {
            const auto dx = bx - ax, dy = by - ay;
            const auto t = std::clamp(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0.f, 1.f);
            return std::hypot(px - ax - dx * t, py - ay - dy * t);
        }

        // A green disc with a tick, or an empty red ring.
        void Mark(std::vector<std::uint32_t>& picture, int row, bool there)
        {
            const int cy = MarkY + row * RowStep;
            const int reach = static_cast<int>(MarkRadius) + 1;
            for (int y = -reach; y <= reach; y++)
            {
                for (int x = -reach; x <= reach; x++)
                {
                    auto& pixel = picture[(cy + y) * Width + MarkX + x];
                    const auto fx = static_cast<float>(x), fy = static_cast<float>(y);
                    const auto r = std::hypot(fx, fy);
                    if (!there)
                    {
                        pixel = Blend(pixel, Red, Edge(1.5f - std::fabs(r - MarkRadius + 1.5f)));
                        continue;
                    }

                    pixel = Blend(pixel, Green, Edge(MarkRadius - r));
                    const auto tick = std::min(Away(fx, fy, -8.f, 0.f, -2.f, 6.f), Away(fx, fy, -2.f, 6.f, 8.f, -6.f));
                    pixel = Blend(pixel, White, Edge(2.f - tick));
                }
            }
        }
    }

    SetupScreen::SetupScreen(const std::string& game, bool checkShaders)
    {
        std::fill(std::begin(_there), std::end(_there), true);
        for (const auto& [folder, file] : Files)
        {
            _there[folder] = _there[folder] && Exists(game + "/" + file);
        }

        _there[Folders] = !checkShaders || Exists(Shaders);
    }

    bool SetupScreen::Missing() const
    {
        return std::find(std::begin(_there), std::end(_there), false) != std::end(_there);
    }

    std::string SetupScreen::Describe() const
    {
        std::string text;
        for (int i = 0; i < Rows; i++)
        {
            if (!_there[i])
            {
                text += (text.empty() ? "" : ", ") + std::string(Names[i]);
            }
        }

        return text;
    }

    std::vector<std::uint32_t> SetupScreen::Draw(Page page) const
    {
        std::vector<unsigned char> grey(static_cast<size_t>(Width) * (TextList + TextTitle * TextTitles + TextLine * TextLines));
        auto size = static_cast<mz_ulong>(grey.size());
        mz_uncompress(grey.data(), &size, SetupText, sizeof(SetupText));

        std::vector<std::uint32_t> picture(static_cast<size_t>(Width) * Height, Blend(0, Paper, 1.f));
        const auto words = [&](int from, int to, int rows, const float* colour)
        {
            for (int i = 0; i < rows * Width; i++)
            {
                auto& pixel = picture[static_cast<size_t>(to) * Width + i];
                pixel = Blend(pixel, colour, static_cast<float>(grey[static_cast<size_t>(from) * Width + i]) / 255.f);
            }
        };
        const auto line = [&](Line which, int y, const float* colour)
        {
            words(TextList + TextTitle * TextTitles + TextLine * which, y, TextLine, colour);
        };

        words(TextList + TextTitle * static_cast<int>(page), TitleY, TextTitle, White);
        words(0, 0, TextList, White);
        for (int i = 0; i < Rows; i++)
        {
            Mark(picture, i, _there[i]);
        }

        if (page == Page::Missing)
        {
            int y = FirstLine;
            if (std::find(_there, _there + Folders, false) != _there + Folders)
            {
                line(Copy, y, White);
                y += TextLine;
            }

            if (!_there[Folders])
            {
                line(Compiler, y, White);
                y += TextLine;
            }

            line(Again, y, White);
        }
        else if (page == Page::Ready)
        {
            for (int y = 0; y < ButtonHeight; y++)
            {
                for (int x = 0; x < ButtonWidth; x++)
                {
                    const auto dx = static_cast<float>(std::max({ButtonRound - x, x - (ButtonWidth - 1 - ButtonRound), 0}));
                    const auto dy = static_cast<float>(std::max({ButtonRound - y, y - (ButtonHeight - 1 - ButtonRound), 0}));
                    auto& pixel = picture[static_cast<size_t>(ButtonY + y) * Width + ButtonX + x];
                    pixel = Blend(pixel, White, Edge(static_cast<float>(ButtonRound) - std::hypot(dx, dy)));
                }
            }

            line(Press, ButtonY + (ButtonHeight - TextLine) / 2, Paper);
            line(Makes, UnderButton, White);
            line(NotNow, UnderButton + TextLine - 2, White);
        }
        else
        {
            line(page == Page::Updated ? Back : Wait, FirstLine, White);
        }

        return picture;
    }

#if defined(__vita__)
    SetupScreen::~SetupScreen()
    {
        if (_memory >= 0)
        {
            sceDisplaySetFrameBuf(nullptr, SCE_DISPLAY_SETBUF_NEXTFRAME);
            sceDisplayWaitVblankStart();
            sceKernelFreeMemBlock(_memory);
        }
    }

    void SetupScreen::Show(Page page)
    {
        constexpr unsigned int Block = 2 * 1024 * 1024;
        if (_memory < 0)
        {
            _memory = sceKernelAllocMemBlock("setup screen", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, Block, nullptr);
            if (_memory < 0 || sceKernelGetMemBlockBase(_memory, &_pixels) < 0)
            {
                return;
            }
        }

        const auto picture = Draw(page);
        std::copy(picture.begin(), picture.end(), static_cast<std::uint32_t*>(_pixels));
        SceDisplayFrameBuf frame{};
        frame.size = sizeof(frame);
        frame.base = _pixels;
        frame.pitch = Width;
        frame.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
        frame.width = Width;
        frame.height = Height;
        sceDisplaySetFrameBuf(&frame, SCE_DISPLAY_SETBUF_NEXTFRAME);
    }

    SetupScreen::Answer SetupScreen::Ask() const
    {
        // The press that opened the app may still be down.
        constexpr unsigned int Buttons = SCE_CTRL_CROSS | SCE_CTRL_CIRCLE;
        bool released = false;
        while (true)
        {
            SceCtrlData pad{};
            sceCtrlPeekBufferPositive(0, &pad, 1);
            const auto down = pad.buttons & Buttons;
            if (released && down != 0)
            {
                return (down & SCE_CTRL_CROSS) != 0 ? Answer::Cross : Answer::Circle;
            }

            released = released || down == 0;
            sceDisplayWaitVblankStart();
        }
    }
#else
    SetupScreen::~SetupScreen() = default;

    void SetupScreen::Show(Page page)
    {
        if (auto* f = std::fopen("/tmp/needs.ppm", "wb"))
        {
            std::fprintf(f, "P6 %d %d 255\n", Width, Height);
            for (const auto p : Draw(page))
            {
                const unsigned char rgb[3] = {static_cast<unsigned char>(p), static_cast<unsigned char>(p >> 8), static_cast<unsigned char>(p >> 16)};
                std::fwrite(rgb, 1, 3, f);
            }

            std::fclose(f);
        }
    }

    SetupScreen::Answer SetupScreen::Ask() const { return Answer::Cross; }
#endif
}

#endif
