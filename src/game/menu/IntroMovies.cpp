#include "game/menu/IntroMovies.h"

#include <algorithm>
#include <utility>

#include "core/Console.h"
#include "core/Files.h"
#include "engine/platform/Input.h"
#include "engine/render/Renderer.h"
#include "formats/Flc.h"
#include "formats/MdkData.h"
#include "game/menu/Ui.h"
#include "game/menu/VideoPlayer.h"

namespace Mdk::Game::Menu
{
    using Formats::Flc;

    const std::vector<std::string>& IntroMovies::Movies()
    {
        static const std::vector<std::string> movies = {"MISC/FLIC/SHINY.FLC", "MISC/FLIC/PIE.FLC"};
        return movies;
    }

    IntroMovies::IntroMovies(Ui& ui) : _ui(ui), _video(std::make_shared<VideoPlayer>(ui))
    {
        LoadNext();
        if (_loading)
        {
            ShowTitle();
        }
    }

    void IntroMovies::ShowTitle()
    {
        auto path = _ui.Data()->PathOf("MISC/FLIC/MDK12.FLC");
        auto movie = File::Exists(path) ? Flc::Load(path) : nullptr;
        if (movie == nullptr)
        {
            return;
        }

        while (movie->NextFrame())
        {
        }

        _video->ShowStill(movie->Width(), movie->Height(), movie->Indices, movie->Palette);
    }

    void IntroMovies::LoadNext()
    {
        _loading = false;
        while (_index < Movies().size())
        {
            _file = {};
            _file.open(_ui.Data()->PathOf(Movies()[_index]), std::ios::binary | std::ios::ate);
            if (_file && _file.tellg() > 0)
            {
                _bytes.assign(static_cast<size_t>(_file.tellg()), byte{0});
                _file.seekg(0);
                _read = 0;
                _loadTime = 0.f;
                _loading = true;
                return;
            }

            _index++;
        }

        _done = true;
    }

    void IntroMovies::Load(float delta)
    {
        // A slow first frame doesn't skip the bar.
        _loadTime += std::min(delta, 1.f / 30.f);
        auto part = std::min(_loadTime / LoadSeconds, 1.f);
        auto goal = part >= 1.f ? _bytes.size() : static_cast<size_t>(static_cast<float>(_bytes.size()) * part);
        if (goal > _read)
        {
            _file.read(reinterpret_cast<char*>(_bytes.data() + _read), static_cast<std::streamsize>(goal - _read));
            _read = goal;
        }

        if (_read < _bytes.size())
        {
            return;
        }

        _loading = false;
        _file = {};
        const auto& movie = Movies()[_index++];
        if (_video->Play(Flc::Parse(std::exchange(_bytes, {})), VideoPlayer::Pace::Game))
        {
            Console::WriteLine("Intro: " + movie);
            return;
        }

        LoadNext();
    }

    void IntroMovies::Update(Engine::Platform::Input& input, float delta)
    {
        if (_done)
        {
            return;
        }

        if (_loading)
        {
            Load(delta);
            return;
        }

        _video->Update(delta);
        if (!_video->Playing() || input.AnyPressed())
        {
            _video->Stop();
            LoadNext();
        }
    }

    void IntroMovies::Draw()
    {
        if (_done)
        {
            return;
        }

        _video->Draw();
        if (_loading)
        {
            DrawBar();
        }
    }

    void IntroMovies::DrawBar()
    {
        const auto& still = _video->Still();
        if (!still.has_value())
        {
            return;
        }

        constexpr float ByteMax = 255.f;
        auto colour = [&still](int index)
        {
            const auto* c = still->Palette.data() + index * 3;
            return Vector4(c[0], c[1], c[2], ByteMax) / ByteMax;
        };
        auto& view = *_ui.View;
        view.Layout(ScreenView::Fit::Inside);
        auto part = static_cast<float>(_read) / static_cast<float>(_bytes.size());
        view.Fill(RectangleF(Bar.X, Bar.Y, Bar.Width * part, Bar.Height), colour(BarFill));
        _ui.Renderer().FrameRect(view.ToCanvas(Bar), view.Scale(), colour(BarFrame));
    }
}
