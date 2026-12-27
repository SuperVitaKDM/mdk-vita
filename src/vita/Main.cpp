// The PS Vita's start: the clocks, the folders, then the game as on a PC.
//   ux0:data/MDK            the original game's files (MISC, TRAVERSE, FALL3D, STREAM)
//   ux0:data/MDK/real       this port's settings, saves and logs
//   ux0:data/MDK/real/args.txt   options, one a line (tests), e.g. --level=7
#if defined(__vita__) || defined(MDK_VITA_TEST)

#include "core/Console.h"
#include "core/Dictionary.h"
#include "core/DotNet.h"
#include "core/Files.h"
#include "engine/render/GlDevice.h"
#include "formats/MdkData.h"
#include "game/flow/CommandLine.h"
#include "game/flow/Game.h"
#include "vita/Artwork.h"
#include "vita/SetupScreen.h"

#include <cstdio>
#include <exception>
#include <string>
#include <vector>

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>

#if defined(__vita__)
// Of the 365 MB an app of extended memory has; vitaGL's textures and meshes take the rest.
extern "C" int _newlib_heap_size_user = 176 * 1024 * 1024;
extern "C" unsigned int sceUserMainThreadStackSize = 4 * 1024 * 1024;
#endif

namespace
{
    constexpr const char* UserFolder = "ux0:data/MDK/real";
    constexpr const char* Build = "MDK Vita 2.0.21";

    std::string InUser(const char* name) { return std::string(UserFolder) + "/" + name; }

    // What stopped the game, where the next start and FTP find it.
    void Stopped(const std::string& why)
    {
        if (auto* f = std::fopen(InUser("stopped.txt").c_str(), "w"))
        {
            std::fprintf(f, "%s\n%s\n", Build, why.c_str());
            std::fclose(f);
        }

        Mdk::Console::WriteLine("STOPPED: " + why);
    }
}

int main()
{
    using namespace Mdk;
    sceIoMkdir("ux0:data/MDK", 0777);
    sceIoMkdir(UserFolder, 0777);
    // The last run's notes stay as last_*.txt: a crash can be looked at after a new start.
    for (const char* name : {"start.txt", "errors.txt", "stopped.txt"})
    {
        const auto last = InUser((std::string("last_") + name).c_str());
        std::remove(last.c_str());
        std::rename(InUser(name).c_str(), last.c_str());
    }

    std::freopen(InUser("start.txt").c_str(), "w", stdout);
    std::freopen(InUser("errors.txt").c_str(), "w", stderr);
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
    Console::WriteLine(Build);
    try
    {
        std::vector<std::string> args;
        if (File::Exists(InUser("args.txt")))
        {
            for (const auto& line : File::ReadAllLines(InUser("args.txt")))
            {
                if (auto arg = Str::Trim(line); !arg.empty())
                {
                    args.push_back(arg);
                }
            }
        }

#if defined(__vita__)
        {
            using VitaApp::SetupScreen;
            // Settings: the game has run here, its graphics too.
            SetupScreen setup("ux0:data/MDK", !File::Exists(InUser("settings.cfg")));
            if (setup.Missing())
            {
                Stopped("Missing: " + setup.Describe());
                std::fflush(nullptr);
                setup.Show(SetupScreen::Page::Missing);
                while (setup.Ask() != SetupScreen::Answer::Cross)
                {
                }

                sceKernelExitProcess(0);
                return 1;
            }

            const VitaApp::Artwork art("ux0:data/MDK", InUser("bubble.txt"));
            if (args.empty() && (art.Outdated() || art.Wanted()))
            {
                const bool update = art.Outdated();
                const bool restart = !update || art.MayRestart();
                bool made = false;
                if (update)
                {
                    if (restart)
                    {
                        setup.Show(SetupScreen::Page::Updated);
                    }

                    made = art.Install();
                }
                else
                {
                    setup.Show(SetupScreen::Page::Ready);
                    if (setup.Ask() == SetupScreen::Answer::Cross)
                    {
                        setup.Show(SetupScreen::Page::Working);
                        made = art.Install();
                    }
                }

                Console::WriteLine(std::string(update ? "After an update, the bubble is " : "The bubble is ") + (made ? "made" : "left as it is"));
                if (made || !update)
                {
                    art.Settle(made);
                }

                if (made && restart)
                {
                    std::fflush(nullptr);
                    sceIoSync("ur0:", 0);
                    sceIoSync("ux0:", 0);
                    // Time to read the screen.
                    sceKernelDelayThread(3 * 1000 * 1000);
                    scePowerRequestColdReset();
                    // Should it not restart, the game goes on.
                    sceKernelDelayThread(10 * 1000 * 1000);
                }
            }
        }
#endif

        auto data = Formats::MdkData::Find();
        if (data == nullptr)
        {
            Stopped("The game's files are not in ux0:data/MDK");
            sceKernelExitProcess(0);
            return 1;
        }

        auto options = Game::Flow::CommandLine::Options(Game::Flow::CommandLine::Parse(args));
        if (!options.has_value())
        {
            Stopped("args.txt has an option that isn't known");
            sceKernelExitProcess(0);
            return 1;
        }

        {
            Game::Flow::Game game(data, *options);
            Console::WriteLine("The game is ready: " + Engine::Render::GlDevice::Memory());
            game.Run();
        }

        Console::WriteLine("The game ended by itself");
    }
    catch (const std::exception& e)
    {
        Stopped(e.what());
    }

    std::fflush(nullptr);
    sceKernelExitProcess(0);
    return 0;
}

#endif
