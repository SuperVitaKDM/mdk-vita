#include "game/scripts/EndLevel.h"

#include <algorithm>
#include <format>

#include "formats/Arena.h"
#include "formats/Dti.h"
#include "game/kurt/Kurt.h"
#include "game/level/LevelData.h"
#include "game/level/MaterialResolver.h"
#include "game/scripts/ScriptMath.h"
#include "game/scripts/ScriptRuntime.h"

namespace Mdk::Game::Scripts
{
    std::string EndLevel::Arena() const
    {
        return _arena != nullptr ? _arena->Name : "";
    }

    void EndLevel::Start(ScriptRuntime& runtime)
    {
        _runtime = &runtime;
        _arena = nullptr;
        for (const auto& a : runtime.Level->Arenas)
        {
            if (a->Name == runtime.CurrentArena)
            {
                _arena = a;
                break;
            }
        }

        if (_arena != nullptr)
        {
            for (auto triangle : HighestFirst(*runtime.Level, *_arena))
            {
                _queue.push_back(triangle);
            }

            _mostPieces = static_cast<size_t>(_arena->TriangleCount()) * PiecesPerTriangle;
            _pieces.reserve(_mostPieces);
        }

        _middle = runtime.Kurt->Feet;
        auto angle = [&runtime] { return static_cast<float>(runtime.Rng->Next(RandomRange) - TumbleMiddle) * TumbleScale; };
        for (auto& tumble : _tumbles)
        {
            auto z = angle();
            auto y = angle();
            auto x = angle();
            tumble = TumbleOf(x, y, z);
        }

        runtime.Kurt->Frozen = true;
        runtime.Kurt->Rising = true;
        runtime.RaiseShake(StartShake);
    }

    std::vector<int> EndLevel::HighestFirst(const Level::LevelData& level, const Formats::Arena& arena)
    {
        auto archives = level.ArchivesOf(arena);
        std::vector<int> triangles;
        for (auto t = 0; t < arena.TriangleCount(); t++)
        {
            if ((arena.TriangleFlags[t] & Hidden) != 0)
            {
                continue;
            }

            if (!Level::MaterialResolver::IsDrawn(arena.TriangleMaterials[t], arena.Materials, archives))
            {
                continue;
            }

            triangles.push_back(t);
        }

        // OrderByDescending is a stable sort.
        std::stable_sort(triangles.begin(), triangles.end(), [&](int a, int b) { return Top(arena, a) > Top(arena, b); });
        return triangles;
    }

    float EndLevel::Top(const Formats::Arena& arena, int triangle)
    {
        auto top = arena.Vertices[arena.TriangleIndices[triangle * 3]].Z;
        for (auto k = 1; k < 3; k++)
        {
            top = MathF::Max(top, arena.Vertices[arena.TriangleIndices[triangle * 3 + k]].Z);
        }

        return top;
    }

    void EndLevel::Update(float ticks)
    {
        if (_done || _runtime == nullptr)
        {
            return;
        }

        auto& kurt = *_runtime->Kurt;
        _ticks++;
        TearOff(_runtime->Rng->Next(PiecesPerTick));
        MovePieces(ticks);

        // Kurt takes off, turns and rises (0x40b558).
        _turn = MathF::Min(_turn + TurnGrowth * ticks, TurnMax);
        kurt.Yaw -= _turn * ticks;
        _riseSpeed = RiseSpeed(_riseSpeed, ticks);
        kurt.Feet = kurt.Feet + Vector3(0.0f, 0.0f, _riseSpeed * ticks);
        _limit += _riseSpeed * ticks;
        _takeoff += ticks;
        kurt.Pose = _takeoff < _takeoffFrames ? Game::Kurt::Kurt::PoseFrame{std::string(Takeoff), ToInt(_takeoff)}
                                              : Game::Kurt::Kurt::PoseFrame{std::string(Floating), ToInt(_takeoff)};
        if (_riseSpeed <= FastRise)
        {
            return;
        }

        // The view tilts up, then the screen goes white.
        auto arenaPitch = DefaultPitch;
        for (const auto& a : _runtime->Level->Dti->Arenas)
        {
            if (a.Name == Arena())
            {
                arenaPitch = a.Pitch;
                break;
            }
        }

        auto tilt = (TiltTarget - arenaPitch) * TiltShare;
        if (PitchOffset > tilt)
        {
            PitchOffset = MathF::Max(PitchOffset - TiltSpeed * ticks / Game::Kurt::Kurt::Ticks, tilt);
            kurt.CameraTilt = PitchOffset;
            return;
        }

        _flash += FlashStep * ticks;
        kurt.WhiteFlash = MathF::Max(kurt.WhiteFlash, MathF::Min(_flash, FlashMax));
        if (_flash <= FlashEnd)
        {
            return;
        }

        _done = true;
        if (Finished)
        {
            Finished();
        }
    }

    std::string EndLevel::Describe() const
    {
        // .NET's "0" rounds half away from zero.
        return std::format("end of level: torn {}, pieces {}, rise {:.2f}, tilt {:.1f}, flash {:.0f}",
            _torn.size(), _pieces.size(), _riseSpeed, PitchOffset, MathF::RoundAwayFromZero(_flash));
    }

    float EndLevel::RiseSpeed(float speed, float ticks)
    {
        speed += Rise * ticks;
        return speed > FastRise ? speed + Rise * ticks * FastRiseFactor : speed;
    }

    void EndLevel::TearOff(int count)
    {
        for (auto i = 0; i < count && !_queue.empty() && _pieces.size() < _mostPieces; i++)
        {
            auto triangle = _queue.front();
            _queue.pop_front();
            _torn.push_back(triangle);
            Piece piece;
            piece.Triangle = triangle;
            for (auto k = 0; k < 3; k++)
            {
                piece.Corners[k] = _arena->Vertices[_arena->TriangleIndices[triangle * 3 + k]];
                piece.Uvs[k] = _arena->TriangleUvs[triangle * 3 + k];
            }

            _pieces.push_back(piece);
        }
    }

    void EndLevel::MovePieces(float ticks)
    {
        // The halves made now come at the end: their turn is the next tick.
        auto count = _pieces.size();
        for (size_t i = 0; i < count; i++)
        {
            auto& piece = _pieces[i];
            if (piece.Phase == Piece::State::Waiting)
            {
                piece.Delay -= ticks;
                if (piece.Delay < 0.0f)
                {
                    piece.Phase = Piece::State::Flying;
                }
            }
            else if (piece.Phase == Piece::State::Splitting)
            {
                if (!IsLarge(piece))
                {
                    auto& random = *_runtime->Rng;
                    piece.Tumble = random.Next(TumblingOf) != 0 ? random.Next(TumbleCount) : NoTumble;
                    piece.Delay = static_cast<float>(random.Next(RandomRange)) * DelayScale;
                    piece.Phase = Piece::State::Waiting;
                }
                else if (_pieces.size() < _mostPieces)
                {
                    // The room is reserved: the piece stays where it is.
                    _pieces.push_back(Split(piece));
                }
            }
        }

        std::erase_if(_pieces, [&](Piece& piece) { return piece.Phase == Piece::State::Flying && !Fly(piece, ticks); });
    }

    bool EndLevel::IsLarge(const Piece& piece)
    {
        auto cross = Vector3::Cross(piece.Corners[0] - piece.Corners[1], piece.Corners[2] - piece.Corners[1]);
        return Vector3::Dot(cross, cross) > LargePiece;
    }

    EndLevel::Piece EndLevel::Split(Piece& piece)
    {
        auto side = [&piece](int a, int b)
        {
            auto d = piece.Corners[a] - piece.Corners[b];
            return Vector3::Dot(d, d);
        };
        auto first = side(0, 1);
        auto second = side(1, 2);
        auto third = side(2, 0);
        auto a = 0;
        auto b = 2;
        if (second > first && second > third)
        {
            a = 1;
        }
        else if (first > second && first > third)
        {
            b = 1;
        }

        auto corner = (piece.Corners[a] + piece.Corners[b]) * 0.5f;
        auto uv = (piece.Uvs[a] + piece.Uvs[b]) * 0.5f;
        auto other = piece;
        piece.Corners[a] = corner;
        piece.Uvs[a] = uv;
        other.Corners[b] = corner;
        other.Uvs[b] = uv;
        return other;
    }

    bool EndLevel::Fly(Piece& piece, float ticks) const
    {
        piece.RiseSpeed += Rise * ticks;
        auto up = piece.RiseSpeed * ticks;
        piece.Risen += up;
        if (piece.Risen > _limit)
        {
            return false;
        }

        if (piece.Spin < SpinMax)
        {
            piece.Spin += SpinGrowth * ticks;
        }

        auto angle = ScriptMath::ToRadians(piece.Spin);
        auto sine = MathF::Sin(angle);
        auto cosine = MathF::Cos(angle);
        auto centre = Vector3::Zero();
        for (auto& corner : piece.Corners)
        {
            auto x = corner.X - _middle.X;
            auto y = corner.Y - _middle.Y;
            corner = Vector3(_middle.X + x * cosine - y * sine, _middle.Y + y * cosine + x * sine, corner.Z + up);
            centre = centre + corner;
        }

        if (piece.Tumble != NoTumble)
        {
            centre = centre / 3.0f;
            for (auto& corner : piece.Corners)
            {
                corner = centre + Vector3::Transform(corner - centre, _tumbles[piece.Tumble]);
            }
        }

        return true;
    }

    Matrix4x4 EndLevel::TumbleOf(float x, float y, float z)
    {
        auto sx = MathF::Sin(ScriptMath::ToRadians(x));
        auto cx = MathF::Cos(ScriptMath::ToRadians(x));
        auto sy = MathF::Sin(ScriptMath::ToRadians(y));
        auto cy = MathF::Cos(ScriptMath::ToRadians(y));
        auto sz = MathF::Sin(ScriptMath::ToRadians(z));
        auto cz = MathF::Cos(ScriptMath::ToRadians(z));
        return Matrix4x4(
            cy * cz, sx * sy * cz + cx * sz, sx * sz - cx * sy * cz, 0.0f,
            -cy * sz, cx * cz - sx * sy * sz, cx * sy * sz + sx * cz, 0.0f,
            sy, -sx * cy, cx * cy, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f);
    }
}
