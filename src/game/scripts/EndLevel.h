#pragma once

#include <array>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/DotNet.h"
#include "core/Numerics.h"

namespace Mdk::Formats
{
    class Arena;
}

namespace Mdk::Game::Level
{
    class LevelData;
}

namespace Mdk::Game::Scripts
{
    class ScriptRuntime;

    // The end of a level (endlev.c: 0x40a9e0, 0x40ad9c each frame, pieces 0x40b280, Kurt
    // 0x40b558; end_level.gd). The visible triangles of Kurt's arena are taken from the highest down:
    // each tick 0-7 more are torn off. The pieces make the tornado (read in MDK3DFX.EXE: 0x40ced0 start,
    // 0x40d28c each tick, 0x40d38c a new piece, 0x40d48c, 0x40d728 and 0x40d770 its three states):
    //
    //   split in two across the longest side, once a tick, while large (|cross|² > 100000) ─► wait 0-6.6
    //   ticks ─► fly: up (vz += 0.025 per tick), around where Kurt stood (the spin grows by 0.15° per
    //   tick up to 2.5°), 3 of 4 tumbling by one of 8 random turns ──500 more than Kurt rose──► gone
    //
    // There are at most 4 pieces per triangle of the arena; without a free one the large ones wait.
    // Kurt takes off (K_TAKEOF, then K_FLOATC), turns ever faster (0.15° per tick², up to 2.5° per
    // tick) and rises with them (0.025 per tick²); once he rises faster than 3 units per tick his rise
    // speeds up three times as fast and the view tilts up (22.5° per second, to (-60 - the arena's
    // pitch) / 2), then the screen goes white (8 per tick); past 300 the level is over.
    //
    //   Kurt: rise ──vz > 3──► tilt up ──► white flash ──> 300──► Finished
    class EndLevel
    {
    public:
        // A piece of a torn-off triangle: its corners as they fly, their texture coordinates.
        struct Piece
        {
            enum class State { Splitting, Waiting, Flying };

            int Triangle = 0;
            std::array<Vector3, 3> Corners;
            std::array<Vector2, 3> Uvs;
            State Phase = State::Splitting;
            // Ticks before it flies.
            float Delay = 0.0f;
            float RiseSpeed = 0.0f;
            float Risen = 0.0f;
            float Spin = 0.0f;
            // Its turn of _tumbles each tick, or none.
            int Tumble = NoTumble;
        };

        static constexpr int NoTumble = -1;
        static constexpr std::string_view Takeoff = "K_TAKEOF";

        explicit EndLevel(int takeoffFrames) : _takeoffFrames(takeoffFrames) {}

        std::function<void()> Finished;

        // Added to the camera pitch (degrees, negative looks up; 0x573b1c).
        float PitchOffset = 0.0f;

        // The arena torn apart.
        std::string Arena() const;

        // The triangles torn off so far, in order (the view hides them).
        const std::vector<int>& Torn() const { return _torn; }

        const std::vector<Piece>& Pieces() const { return _pieces; }

        // Counts the updates: the pieces only move in them.
        int Ticks() const { return _ticks; }

        // Starts in Kurt's arena: he stops, the screen shakes.
        void Start(ScriptRuntime& runtime);

        // The visible triangles of an arena (shown, with a drawn material), the highest top first.
        static std::vector<int> HighestFirst(const Level::LevelData& level, const Formats::Arena& arena);

        void Update(float ticks);

        // For tests: the triangles torn off, the pieces flying, the tilt and the flash.
        std::string Describe() const;

        // Kurt's rise speed after a step: 0.025 per tick², three times that above 3 per tick.
        static float RiseSpeed(float speed, float ticks);

    private:
        static constexpr std::string_view Floating = "K_FLOATC";
        static constexpr float Rise = 0.025f;
        static constexpr float SpinGrowth = 0.15f;
        static constexpr float SpinMax = 2.5f;
        static constexpr float Limit = 500.0f;
        static constexpr int PiecesPerTick = 8;
        static constexpr int PiecesPerTriangle = 4;
        // The squared cross product of a piece's sides above which it's split (0x490ff4).
        static constexpr float LargePiece = 100000.0f;
        // rand() (0-32767) to ticks of waiting, and to degrees of tumbling per tick around the middle.
        static constexpr int RandomRange = 0x8000;
        static constexpr float DelayScale = 0.0002f;
        static constexpr float TumbleScale = 0.0008544921875f;
        static constexpr int TumbleMiddle = 0x41C2;
        static constexpr int TumbleCount = 8;
        // One piece in this many doesn't tumble.
        static constexpr int TumblingOf = 4;
        static constexpr float FastRise = 3.0f;
        static constexpr float FastRiseFactor = 2.0f;
        static constexpr float TurnGrowth = 0.15f;
        static constexpr float TurnMax = 2.5f;
        static constexpr float TiltSpeed = 22.5f;
        static constexpr float TiltTarget = -60.0f;
        static constexpr float TiltShare = 0.5f;
        static constexpr float DefaultPitch = 4.0f;
        static constexpr float FlashStep = 8.0f;
        static constexpr float FlashEnd = 300.0f;
        static constexpr float FlashMax = 255.0f;
        static constexpr float StartShake = 5.0f;
        // Triangle flag of hidden triangles (group_set_state).
        static constexpr uint Hidden = 0x10;

        int _takeoffFrames;
        std::deque<int> _queue;
        std::vector<int> _torn;
        std::vector<Piece> _pieces;
        // What the pieces turn around, and how many there may be.
        Vector3 _middle;
        size_t _mostPieces = 0;
        std::array<Matrix4x4, TumbleCount> _tumbles;
        float _limit = Limit;
        int _ticks = 0;
        ScriptRuntime* _runtime = nullptr;
        std::shared_ptr<Formats::Arena> _arena;
        float _riseSpeed = 0.0f;
        float _turn = 0.0f;
        float _flash = 0.0f;
        float _takeoff = 0.0f;
        bool _done = false;

        static float Top(const Formats::Arena& arena, int triangle);

        // The next count highest triangles become pieces.
        void TearOff(int count);

        // Each piece splits, waits or flies; those too high go.
        void MovePieces(float ticks);

        static bool IsLarge(const Piece& piece);

        // Halves a piece across its longest side and returns the other half.
        static Piece Split(Piece& piece);

        // False once it's too high.
        bool Fly(Piece& piece, float ticks) const;

        // The turn around x, then y, then z of 0x46ce50 (for row vectors).
        static Matrix4x4 TumbleOf(float x, float y, float z);
    };
}
