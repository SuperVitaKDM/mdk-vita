#pragma once

#include <array>
#include <vector>

#include "core/Numerics.h"
#include "game/objects/MdkObject.h"

namespace Mdk::Game::Objects
{
    // An object behind a glass pane whole behind it. The original draws back to front without a
    // depth buffer: the object first, then the pane over all of it; with one, the parts that reach
    // through the pane showed without its colour (LEVEL3 HMO_2: the cow's belly in her tank, a black
    // square). As FloorPull the other way round: scaled away from the eye, the same on screen, until
    // its nearest corner is behind the pane.
    //   eye ●──────────────│──(cow)      pane │: the belly in front of it ─► pushed behind it
    struct GlassPush
    {
        using Pane = std::array<Vector3, 3>;

        static Matrix4x4 Of(const MdkObject& obj, const MdkObject::Parts& pose, Matrix4x4 transform, Vector3 eye, const std::vector<Pane>& panes);

    private:
        // Past the pane, so they don't flicker.
        static constexpr float Past = 0.02f;
        // An eye this near to the pane (or an object reaching this far out) is left alone.
        static constexpr float MaxScale = 1.25f;
    };
}
