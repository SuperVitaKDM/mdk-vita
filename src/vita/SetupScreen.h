#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Mdk::VitaApp
{
    // The first start's screens: what the game still needs (which of the original game's four folders
    // are there, and the shader compiler), or, with all of it there, one press to finish the setup
    // (Artwork). Drawn without the GPU, as vitaGL can't start without the compiler.
    //   something missing ─► Missing ─► closes
    //   all there, the plain bubble still on ─► Ready ─X─► Working ─► the Vita restarts
    //                                             └─O─► the game
    //   all there, the setup done before an update ─► Updated ─► the Vita restarts
    class SetupScreen
    {
    public:
        enum class Page { Missing, Ready, Working, Updated };
        enum class Answer { Cross, Circle };

        // Looks for a few files of each folder in game. checkShaders: not once the game has run here
        // (a Vita that hides the file from the app would be stopped for nothing).
        SetupScreen(const std::string& game, bool checkShaders);

        ~SetupScreen();

        SetupScreen(const SetupScreen&) = delete;
        SetupScreen& operator=(const SetupScreen&) = delete;

        bool Missing() const;

        // What's missing, for the log.
        std::string Describe() const;

        // The picture, 960 x 544, A8B8G8R8.
        std::vector<std::uint32_t> Draw(Page page) const;

        void Show(Page page);

        // Waits for a fresh press.
        Answer Ask() const;

    private:
        static constexpr int Folders = 4;
        static constexpr int Rows = Folders + 1;

        bool _there[Rows];
        int _memory = -1;
        void* _pixels = nullptr;
    };
}
