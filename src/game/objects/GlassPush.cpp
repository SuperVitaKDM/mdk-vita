#include "game/objects/GlassPush.h"

#include "core/DotNet.h"

namespace Mdk::Game::Objects
{
    Matrix4x4 GlassPush::Of(const MdkObject& obj, const MdkObject::Parts& pose, Matrix4x4 transform, Vector3 eye, const std::vector<Pane>& panes)
    {
        auto scale = 1.f;
        for (const auto& pane : panes)
        {
            auto normal = Vector3::Cross(pane[1] - pane[0], pane[2] - pane[0]);
            if (normal.LengthSquared() < 1e-6f)
            {
                continue;
            }

            // The pane's normal towards the eye; the object is on the other side.
            normal = Vector3::Normalize(normal);
            auto near = Vector3::Dot(eye - pane[0], normal);
            if (near < 0.f)
            {
                normal = -normal;
                near = -near;
            }

            if (Vector3::Dot(obj.Position - pane[0], normal) >= 0.f)
            {
                continue;
            }

            auto out = -Past;
            for (size_t p = 0; p < pose.size(); p++)
            {
                if ((obj.HiddenParts & (1 << (static_cast<int>(p) & 31))) != 0)
                {
                    continue;
                }

                for (const auto& vertex : pose[p])
                {
                    out = MathF::Max(out, Vector3::Dot(Vector3::Transform(vertex, transform) - pane[0], normal));
                }
            }

            if (out <= -Past || out >= near)
            {
                continue;
            }

            auto push = (near + Past) / (near - out);
            if (push <= MaxScale)
            {
                scale = MathF::Max(scale, push);
            }
        }

        if (scale == 1.f)
        {
            return transform;
        }

        auto about = Matrix4x4::CreateScale(scale);
        about.SetTranslation(eye * (1.f - scale));
        return transform * about;
    }
}
