#pragma once

#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "core/DotNet.h"
#include "core/Drawing.h"

namespace Mdk::Engine::Platform
{
    class Input;
}

namespace Mdk::Game::Menu
{
    class Ui;
    class VideoPlayer;

    // The companies' logos before the first main menu, in the copies that have them as movies (Steam's:
    // MISC/FLIC/SHINY.FLC, then PIE.FLC; their OPTIONS.BNI has no INTRO1A splash), as a recording of the
    // Steam copy shows them. The menu's song plays from the start and goes on into the menu. Any key goes
    // on to the next one; a copy without them is done at once.
    //   MDK12.FLC's last frame + bar ──► SHINY, 34 ms a frame ──► its last frame + bar ──► PIE ──► menu
    class IntroMovies
    {
    public:
        explicit IntroMovies(Ui& ui);

        bool Done() const { return _done; }

        void Update(Engine::Platform::Input& input, float delta);

        void Draw();

    private:
        static const std::vector<std::string>& Movies();

        Ui& _ui;
        std::shared_ptr<VideoPlayer> _video;
        size_t _index = 0;
        bool _done = false;
        // A movie is read while the picture before it stays, with a bar under it (colour 3 of the picture's
        // palette, framed by 4, as the levels' loading screen); each took about half a second.
        static constexpr float LoadSeconds = 0.5f;
        static constexpr RectangleF Bar{100.f, 340.f, 400.f, 10.f};
        static constexpr int BarFill = 3;
        static constexpr int BarFrame = 4;
        std::ifstream _file;
        std::vector<byte> _bytes;
        size_t _read = 0;
        float _loadTime = 0.f;
        bool _loading = false;

        // The first picture: Kurt on the logo.
        void ShowTitle();
        // Starts reading the next movie there is; done after the last.
        void LoadNext();
        void Load(float delta);
        void DrawBar();
    };
}
