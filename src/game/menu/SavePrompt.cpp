#include "game/menu/SavePrompt.h"

#include <format>
#include <string_view>

#include "core/Console.h"
#include "core/DotNet.h"
#include "engine/platform/Input.h"
#include "engine/render/Renderer.h"
#include "formats/Fti.h"
#include "game/hud/FontView.h"
#include "game/flow/GameState.h"
#include "game/menu/Ui.h"

namespace Mdk::Game::Menu
{
    using Engine::Platform::Input;
    using Engine::Platform::MenuKey;
    using Engine::Platform::Pointer;

    namespace
    {
        // C#'s char.IsAsciiLetterOrDigit.
        bool IsAsciiLetterOrDigit(char c)
        {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        }
    }

    SavePrompt::SavePrompt(Ui& ui, std::shared_ptr<Fonts> fonts, const Flow::SaveGames& saves, const Flow::SaveGame& save,
        const std::string& name, const std::string& last)
        : _ui(ui), _fonts(std::move(fonts)), _saves(saves), _save(save)
    {
        _entries = saves.Newest();
        _name = saves.FreeName(name.size() > NameLength ? name.substr(0, NameLength) : name);
        _cursor = static_cast<int>(_name.size());
        // New save, unless one was made or loaded before.
        for (size_t i = 0; i < _entries.size(); i++)
        {
            if (_entries[i].Name == last)
            {
                _row = static_cast<int>(i) + 1;
            }
        }

        // A full save (F2) asks at once where to.
        if (save.Kind == Flow::SaveKind::Snapshot)
        {
            OpenList();
        }
    }

    void SavePrompt::OpenList()
    {
        _stage = _entries.empty() ? Stage::Name : Stage::List;
        _grow = 0.f;
    }

    void SavePrompt::ChooseRow(Input& input)
    {
        const auto rows = static_cast<int>(_entries.size()) + 1;
        const auto before = _row;
        if (input.WasPressed(MenuKey::Up))
        {
            _row = (_row + rows - 1) % rows;
        }
        else if (input.WasPressed(MenuKey::Down))
        {
            _row = (_row + 1) % rows;
        }

        if (_row != before)
        {
            _grow = 0.f;
        }

        if (input.WasPressed(MenuKey::Back))
        {
            _closed = true;
        }
        else if (input.WasPressed(MenuKey::Accept))
        {
            _stage = _row == 0 ? Stage::Name : Stage::Overwrite;
            _selected = Yes;
            _grow = 0.f;
            if (_row > 0)
            {
                _over = _entries[_row - 1];
            }
        }
    }

    void SavePrompt::Update(Input& input, float delta)
    {
        _ticks += delta * TicksPerSecond;
        _grow = MathF::Min(_grow + delta * TicksPerSecond, GrowTicks);
        if (_stage == Stage::Saving)
        {
            KeepSaving(delta);
            return;
        }

        if (_stage == Stage::List)
        {
            ChooseRow(input);
            return;
        }

        if (_stage != Stage::Name)
        {
            Ask(input);
            return;
        }

#if defined(__vita__) || defined(MDK_VITA_TEST)
        TurnHeld(input, delta * TicksPerSecond);
#endif
        TypeName(input);
    }

    void SavePrompt::Ask(Input& input)
    {
        if (input.PointerMoved() || input.WasClicked(Pointer::Left))
        {
            auto row = ToInt(MathF::Floor((_ui.View->Pointer(input).Y - RowTop) / RowHeight));
            if (row >= 0 && row < static_cast<int>(Answers().size()))
            {
                Select(row);
            }
        }

        const auto rows = static_cast<int>(Answers().size());
        if (input.WasPressed(MenuKey::Up))
        {
            Select((_selected + rows - 1) % rows);
        }
        else if (input.WasPressed(MenuKey::Down))
        {
            Select((_selected + 1) % rows);
        }

        if (input.WasPressed(MenuKey::Accept) || input.WasClicked(Pointer::Left))
        {
            Answer();
        }
        else if (input.WasPressed(MenuKey::Back))
        {
            _selected = 1;
            Answer();
        }
    }

    void SavePrompt::Select(int row)
    {
        if (row == _selected)
        {
            return;
        }

        _selected = row;
        _grow = 0.f;
    }

    void SavePrompt::Answer()
    {
        if (_stage == Stage::Overwrite)
        {
            if (_selected != Yes)
            {
                OpenList();
                return;
            }

            _name = _over.Name;
            Save();
            return;
        }

        if (_selected != Yes)
        {
            _closed = true;
            return;
        }

        OpenList();
    }

    std::vector<std::vector<byte>> SavePrompt::Answers() const
    {
        return {_ui.Fti->GetTextBytes("ABORT2"), _ui.Fti->GetTextBytes("ABORT3")};
    }

    void SavePrompt::TypeName(Input& input)
    {
        if (input.WasPressed(MenuKey::Back))
        {
            // Back to the list, if there is one.
            OpenList();
            _closed = _stage == Stage::Name;
            return;
        }

        // Enter saves; Space (also an Accept key) doesn't.
        if (input.WasPressed(MenuKey::Accept) && input.Typed().find(' ') == std::string::npos)
        {
            Save();
            return;
        }

        auto length = static_cast<int>(_name.size());
        if (input.WasPressed(MenuKey::Left))
        {
            _cursor = Math::Max(_cursor - 1, 0);
        }

        if (input.WasPressed(MenuKey::Right))
        {
            _cursor = Math::Min(_cursor + 1, length);
        }

#if defined(__vita__) || defined(MDK_VITA_TEST)
        if (input.WasPressed(MenuKey::Up))
        {
            Turn(1);
        }

        if (input.WasPressed(MenuKey::Down))
        {
            Turn(-1);
        }
#endif

        if (input.WasPressed(MenuKey::Home))
        {
            _cursor = 0;
        }

        if (input.WasPressed(MenuKey::End))
        {
            _cursor = length;
        }

#if defined(__vita__) || defined(MDK_VITA_TEST)
        // Triangle deletes saves in their list, not letters here.
        constexpr bool deletes = false;
#else
        constexpr bool deletes = true;
#endif
        if (deletes && input.WasPressed(MenuKey::Delete) && _cursor < length)
        {
            _name.erase(_cursor, 1);
        }

        for (auto c : Str::ToUpper(input.Typed()))
        {
            Type(c);
        }
    }

    void SavePrompt::Turn(int step)
    {
        auto length = static_cast<int>(_name.size());
        if (_cursor >= NameLength)
        {
            _cursor = NameLength - 1;
        }

        // Place 0 is no character: only at the end of the name.
        auto last = _cursor >= length - 1;
        auto places = static_cast<int>(Wheel.size()) + 1;
        auto found = _cursor < length ? Wheel.find(_name[_cursor]) : std::string_view::npos;
        auto place = found == std::string_view::npos ? 0 : static_cast<int>(found) + 1;
        place = (place + step + places) % places;
        if (place == 0 && !last)
        {
            place = step > 0 ? 1 : places - 1;
        }

        if (place == 0)
        {
            _name.resize(static_cast<size_t>(Math::Min(_cursor, length)));
        }
        else if (_cursor < length)
        {
            _name[_cursor] = Wheel[place - 1];
        }
        else
        {
            _name += Wheel[place - 1];
        }
    }

    void SavePrompt::TurnHeld(Input& input, float ticks)
    {
        // In a menu the D-pad only presses; held, it's the game's zoom keys.
        auto up = input.IsDown(MenuKey::Up) || input.IsDown(Engine::Platform::Key::ZoomIn);
        auto down = input.IsDown(MenuKey::Down) || input.IsDown(Engine::Platform::Key::ZoomOut);
        if (up == down)
        {
            _held = 0.f;
            return;
        }

        _held += ticks;
        while (_held >= HoldTicks + HoldStep)
        {
            _held -= HoldStep;
            Turn(up ? 1 : -1);
        }
    }

    void SavePrompt::Type(char c)
    {
        // Backspace, in order with the text (a phone keyboard's corrections).
        if (c == Input::Erase)
        {
            if (_cursor > 0)
            {
                _name.erase(_cursor - 1, 1);
                _cursor--;
            }

            return;
        }

        if (_cursor >= NameLength || !(IsAsciiLetterOrDigit(c) || std::string_view(NameExtra).find(c) != std::string_view::npos))
        {
            return;
        }

        auto length = static_cast<int>(_name.size());
        _name = _name.substr(0, _cursor) + c + (_cursor + 1 < length ? _name.substr(_cursor + 1) : "");
        _cursor++;
    }

    void SavePrompt::Save()
    {
        if (_name.empty())
        {
            return;
        }

        _writer = std::make_unique<Flow::SaveGames::Writer>(_saves, _name, _save);
        _saving = 0.f;
        _stage = Stage::Saving;
    }

    void SavePrompt::KeepSaving(float delta)
    {
        _saving += delta;
        auto written = _writer->WriteTo(_saving / SavingTime);
        if (written && _saving < SavingTime + FullTime)
        {
            return;
        }

        const bool saved = _writer->Finish() && written;
        _writer = nullptr;
        if (!saved)
        {
            _failed = true;
            _stage = Stage::Name;
            return;
        }

        Console::WriteLine(std::format("Saved game {}: level {}", _name, _save.Level));
        _saved = true;
        _closed = true;
    }

    void SavePrompt::Draw()
    {
        auto& view = *_ui.View;
        auto& font = *_fonts->Big;
        view.FillCanvas(Ui::Black);
        if (_stage == Stage::Saving)
        {
            DrawSaving();
            return;
        }

        if (_stage == Stage::List)
        {
            DrawList();
            return;
        }

        if (_stage != Stage::Name)
        {
            auto question = _ui.Fti->GetTextBytes("SV_ASK");
            if (_stage == Stage::Overwrite)
            {
                const auto text = std::format("Overwrite {}?", _over.Name);
                question.assign(text.begin(), text.end());
            }

            DrawLine(question, _stage == Stage::Overwrite ? OverwriteY : RowY - RowHeight, Small);
            if (_stage == Stage::Overwrite)
            {
                const auto when = Flow::SaveGames::When(_over.Time);
                DrawSmall(_over.Level == 0 ? when : std::format("Level {}   {}", Flow::GameState::IndexOf(_over.Level) + 1, when), WhenY);
            }

            const auto answers = Answers();
            for (auto row = 0; row < static_cast<int>(answers.size()); row++)
            {
                auto grow = row == _selected ? Small + (1.f - Small) * _grow / GrowTicks : Small;
                DrawLine(answers[row], RowY + RowHeight * static_cast<float>(row), grow);
            }

            return;
        }

        // The title, the name one character per step, and the blinking cursor.
        auto title = _ui.Fti->GetTextBytes("SV_TITLE");
        view.Text(font, title, (ScreenView::Size.X - static_cast<float>(font.Width(title))) * 0.5f, TitleY);
        for (auto i = 0; i < static_cast<int>(_name.size()); i++)
        {
            std::vector<byte> glyph{static_cast<byte>(_name[i])};
            view.Text(font, glyph, NameX + NameStep * static_cast<float>(i) - static_cast<float>(font.Width(glyph)) * 0.5f, NameY);
        }

#if defined(__vita__) || defined(MDK_VITA_TEST)
        auto& small = *_fonts->Small;
        const auto tell = _failed ? Failed : WheelHint;
        std::vector<byte> hint(tell.begin(), tell.end());
        view.Text(small, hint, MathF::Round((ScreenView::Size.X - static_cast<float>(small.Width(hint))) * 0.5f), WheelHintY);
#endif

        if ((ToInt(_ticks) & BlinkTicks) != 0)
        {
            static constexpr byte cursor[] = {'_'};
            view.Text(font, cursor, NameX + NameStep * static_cast<float>(_cursor) - static_cast<float>(font.Width(cursor)) * 0.5f, NameY);
        }
    }

    void SavePrompt::DrawList()
    {
        auto& view = *_ui.View;
        const auto text = [](std::string_view s) { return std::vector<byte>(s.begin(), s.end()); };
        DrawLine(_ui.Fti->GetTextBytes("SV_ASK"), TitleY, 1.f);
        const auto rows = static_cast<int>(_entries.size()) + 1;
        _top = Math::Clamp(_top, Math::Max(_row - ListRows + 1, 0), _row);
        for (int i = _top; i < Math::Min(_top + ListRows, rows); i++)
        {
            const auto y = ListY + ListRow * static_cast<float>(i - _top);
            const auto scale = i == _row ? ListSmall + (ListLarge - ListSmall) * _grow / GrowTicks : ListSmall;
            if (i == 0)
            {
                view.Text(*_fonts->Big, text(NewSave), ListNameX, y, scale);
                continue;
            }

            const auto& entry = _entries[i - 1];
            const auto level = Flow::GameState::IndexOf(entry.Level) + 1;
            view.Text(*_fonts->Big, text(entry.Level == 0 ? entry.Name : std::format("{}  (Level {})", entry.Name, level)), ListNameX, y, scale);
            view.Text(*_fonts->Small, text(Flow::SaveGames::When(entry.Time)), ListWhenX, y);
        }

        if (rows > ListRows)
        {
            const auto share = ListBar.Height / static_cast<float>(rows);
            view.Fill(ListBar, Vector4(1.f, 1.f, 1.f, 0.15f));
            view.Fill(RectangleF(ListBar.X, ListBar.Y + share * static_cast<float>(_top), ListBar.Width, share * ListRows), Vector4(1.f, 1.f, 1.f, 0.6f));
        }

        DrawSmall(std::string(ListHint), WheelHintY);
    }

    void SavePrompt::DrawSaving()
    {
        auto& view = *_ui.View;
        const auto line = [](const std::string& text) { return std::vector<byte>(text.begin(), text.end()); };
        // Its last frame comes after the file is closed.
        const auto part = _writer != nullptr ? _writer->Written() : 1.f;
        DrawLine(line(std::format("Saving {}", _name)), SavingY, 1.f);
        DrawSmall(Flow::SaveGames::When(_save.Time), SavingWhenY);
        DrawLine(line(std::format("{}%", static_cast<int>(part * 100.f))), PercentY, Small);
        view.Fill(RectangleF(Bar.X, Bar.Y, Bar.Width * part, Bar.Height), BarFill);
        _ui.Renderer().FrameRect(view.ToCanvas(Bar), view.Scale(), BarFrame);
    }

    void SavePrompt::DrawLine(const std::vector<byte>& text, float y, float scale)
    {
        auto& font = *_fonts->Big;
        _ui.View->Text(font, text, (ScreenView::Size.X - static_cast<float>(font.Width(text)) * scale) * 0.5f, y, scale);
    }

    void SavePrompt::DrawSmall(const std::string& text, float y)
    {
        auto& font = *_fonts->Small;
        const std::vector<byte> bytes(text.begin(), text.end());
        _ui.View->Text(font, bytes, MathF::Round((ScreenView::Size.X - static_cast<float>(font.Width(bytes))) * 0.5f), y);
    }
}
