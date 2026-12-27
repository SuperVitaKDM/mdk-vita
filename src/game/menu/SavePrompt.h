#pragma once

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/Drawing.h"
#include "core/Numerics.h"

#include "engine/platform/Window.h"
#include "game/flow/SaveGames.h"

namespace Mdk::Engine::Platform
{
    class Input;
}

namespace Mdk::Game::Menu
{
    class Fonts;
    class Ui;

    // The save prompt after a level (0x42b520(1), each frame 0x42b75c): SV_ASK "Save Game?" with
    // ABORT2 "Yes" and ABORT3 "No", then SV_TITLE "Name for Saved Game" with the name typed below it
    // (up to 8 letters, digits, _ and $), preset to the next level's number. Enter saves, Esc gives
    // up. FONTBIG on black.
    //   Save Game?        y 139
    //       Yes           y 175   the selected line grows from 65 % to full size in 5 ticks
    //       No            y 211
    class SavePrompt
    {
    public:
        static constexpr int NameLength = 8;

        // Asks whether to save `save`; then, when there are saves, which to write over (the port's own: the
        // original asks for the name each time), `last` chosen first. A new one is offered `name`, or a
        // free one.
        //   Save Game? ─Yes─► the list ─┬─ New save ─► the name ─┬─► saves
        //                               └─ a save ─► Overwrite?  ┘
        SavePrompt(Ui& ui, std::shared_ptr<Fonts> fonts, const Flow::SaveGames& saves, const Flow::SaveGame& save,
            const std::string& name, const std::string& last = "");

        // Read-only outside (C#: private set).
        bool Closed() const { return _closed; }

        // Closed after writing the save, under Name.
        bool Saved() const { return _saved; }

        const std::string& Name() const { return _name; }

        // A touch screen's keyboard shows while the name is typed.
        Engine::Platform::Typing Typing() const
        {
            return _stage == Stage::Name && !_closed ? Engine::Platform::Typing::On : Engine::Platform::Typing::Off;
        }

        void Update(Engine::Platform::Input& input, float delta);

        void Draw();

    private:
        enum class Stage { Ask, List, Overwrite, Name, Saving };

        static constexpr float TicksPerSecond = 30.f;
        static constexpr float RowY = 175.f;
        static constexpr float RowHeight = 36.f;
        // The rows under the pointer start 26 above the first baseline.
        static constexpr float RowTop = RowY - RowHeight + 10.f;
        // The list: its title at TitleY, then the rows; more of them scroll.
        static constexpr std::string_view NewSave = "New save";
        static constexpr std::string_view ListHint = "Cross: choose   Circle: back";
        static constexpr float ListY = 72.f;
        static constexpr float ListRow = 30.f;
        static constexpr int ListRows = 8;
        static constexpr float ListNameX = 30.f;
        static constexpr float ListWhenX = 382.f;
        static constexpr float ListSmall = 0.6f;
        static constexpr float ListLarge = 0.8f;
        static constexpr RectangleF ListBar{590.f, 50.f, 4.f, 240.f};
        // Saving: its text and the bar, as the loading screen's.
        static constexpr float SavingY = 200.f;
        static constexpr float PercentY = 260.f;
        static constexpr float SavingWhenY = 225.f;
        // The question with the time under it, over the answers.
        static constexpr float OverwriteY = 112.f;
        static constexpr float WhenY = 134.f;
        static constexpr RectangleF Bar{10.f, 290.f, 580.f, 20.f};
        static constexpr Vector4 BarFill{0.f, 1.f, 0.f, 1.f};
        static constexpr Vector4 BarFrame{0.f, 151.f / 255.f, 0.f, 1.f};
        // A save is small: the bar takes this long (seconds) to be seen, then stays full a moment.
        static constexpr float SavingTime = 0.6f;
        static constexpr float FullTime = 0.25f;
        static constexpr std::string_view Failed = "Couldn't save. Is the memory card full?";
        static constexpr int Yes = 0;
        static constexpr float Small = 0.65f;
        static constexpr float GrowTicks = 5.f;
        // The name: the title's baseline, then one character per 28 pixels from x 202, baseline 200.
        static constexpr float TitleY = 31.f;
        static constexpr float NameX = 202.f;
        static constexpr float NameY = 200.f;
        static constexpr float NameStep = 28.f;
        static constexpr const char* NameExtra = "_$";
        // Turn's characters, and the line that tells the buttons.
        static constexpr std::string_view Wheel = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
        static constexpr std::string_view WheelHint = "Up/Down: change   Left/Right: move   Cross: save   Circle: back";
        static constexpr float WheelHintY = 330.f;
        // Held this many ticks, it turns every few.
        static constexpr float HoldTicks = 12.f;
        static constexpr float HoldStep = 3.f;
        // The cursor blinks every 8 frames (0x5742e8 & 8).
        static constexpr int BlinkTicks = 8;

        Ui& _ui;
        std::shared_ptr<Fonts> _fonts;
        Flow::SaveGames _saves;
        Flow::SaveGame _save;
        Stage _stage = Stage::Ask;
        int _selected = Yes;
        float _grow = 0;
        std::string _name;
        // The list's saves (its rows after New save), the row chosen and the first shown.
        std::vector<Flow::SaveGames::Entry> _entries;
        int _row = 0;
        int _top = 0;
        // The save to write over.
        Flow::SaveGames::Entry _over;
        int _cursor = 0;
        float _ticks = 0;
        float _held = 0;
        bool _closed = false;
        bool _saved = false;
        bool _failed = false;
        float _saving = 0;
        std::unique_ptr<Flow::SaveGames::Writer> _writer;

        // The answers of Ask and Overwrite.
        std::vector<std::vector<byte>> Answers() const;

        // To the list, or with no saves to the name.
        void OpenList();

        void ChooseRow(Engine::Platform::Input& input);

        void DrawList();

        // Writes on, up to the bar's end; then closes.
        void KeepSaving(float delta);

        // Yes or No: up and down or the mouse choose, Enter, Space or a click confirms, Esc says no.
        void Ask(Engine::Platform::Input& input);

        void Select(int row);

        void Answer();

        // Typed characters replace the one at the cursor; Backspace and Delete remove one,
        // Left, Right, Home and End move the cursor.
        void TypeName(Engine::Platform::Input& input);

        void Type(char c);

        // Without a keyboard (the Vita): the character at the cursor one on (or back) through
        // the letters and digits; past them, at the end of the name, none.
        //   (none) ─► A ... Z ─► 0 ... 9 ─► (none)
        void Turn(int step);

        // Held, Up and Down go on turning.
        void TurnHeld(Engine::Platform::Input& input, float ticks);

        void Save();

        void DrawSaving();

        // A line centred on baseline `y`, scaled about its centre.
        void DrawLine(const std::vector<byte>& text, float y, float scale);

        // The same in the small font.
        void DrawSmall(const std::string& text, float y);
    };
}
