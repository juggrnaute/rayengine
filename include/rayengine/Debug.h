// RayEngine - drawing from code, to see what it does: lines, rays, spheres, boxes and words in the
// world, over the picture in the editor's Scene panel while playing (on top of everything, not hidden
// behind things). Each lasts `seconds` (0: this frame only, for code that draws every frame). Nothing is
// drawn in a game build, and there the calls cost next to nothing (2 ns); in the editor, about 20 ns a line to keep.
#pragma once

#include "rayengine/Math.h"
#include "rayengine/detail/Api.h"

#include <string>

namespace ray
{
    namespace Debug
    {
        // A line from `from` to `to`.
        inline void Line(const Vec3& from, const Vec3& to, const Color& colour = Color(), float seconds = 0.f)
        {
            if (!detail::g_api)
                return;
            const float a[3] = { from.x, from.y, from.z }, b[3] = { to.x, to.y, to.z }, c[3] = { colour.r, colour.g, colour.b };
            detail::g_api->debugLine(detail::g_api->engine, a, b, c, seconds);
        }

        // A line from `from` along `direction` (its length is the line's: `Ray(eye, forward * 10.f)` is 10 metres).
        inline void Ray(const Vec3& from, const Vec3& direction, const Color& colour = Color(), float seconds = 0.f)
        {
            Line(from, from + direction, colour, seconds);
        }

        // A small cross of three lines at `point`, `size` metres across: where something is.
        inline void Point(const Vec3& point, float size = 0.2f, const Color& colour = Color(), float seconds = 0.f)
        {
            const float h = 0.5f * size;
            Line(point - Vec3{ h, 0.f, 0.f }, point + Vec3{ h, 0.f, 0.f }, colour, seconds);
            Line(point - Vec3{ 0.f, h, 0.f }, point + Vec3{ 0.f, h, 0.f }, colour, seconds);
            Line(point - Vec3{ 0.f, 0.f, h }, point + Vec3{ 0.f, 0.f, h }, colour, seconds);
        }

        // A sphere of `radius` metres around `center`: three circles, 24 lines each (a reach, a hearing range).
        inline void Sphere(const Vec3& center, float radius, const Color& colour = Color(), float seconds = 0.f)
        {
            constexpr int kSegments = 24;
            const Vec3 axes[3][2] = { { { 1.f, 0.f, 0.f }, { 0.f, 1.f, 0.f } }, { { 1.f, 0.f, 0.f }, { 0.f, 0.f, 1.f } },
                { { 0.f, 1.f, 0.f }, { 0.f, 0.f, 1.f } } };
            for (const auto& plane : axes)
            {
                Vec3 previous = center + plane[0] * radius;
                for (int i = 1; i <= kSegments; ++i)
                {
                    const float a = 6.2831853f * float(i) / float(kSegments);
                    const Vec3 next = center + (plane[0] * std::cos(a) + plane[1] * std::sin(a)) * radius;
                    Line(previous, next, colour, seconds);
                    previous = next;
                }
            }
        }

        // A box around `center`, `halfSize` metres from the centre to each side, turned by `rotation`: twelve lines.
        inline void Box(const Vec3& center, const Vec3& halfSize, const Quat& rotation = Quat(), const Color& colour = Color(), float seconds = 0.f)
        {
            auto corner = [&](int i) {
                return center + rotation.Rotate({ (i & 1) ? halfSize.x : -halfSize.x, (i & 2) ? halfSize.y : -halfSize.y,
                    (i & 4) ? halfSize.z : -halfSize.z });
            };
            for (int i = 0; i < 8; ++i)
                for (int bit = 1; bit < 8; bit <<= 1)
                    if (!(i & bit))
                        Line(corner(i), corner(i | bit), colour, seconds);
        }

        // Words at `at` in the world (an object's state over its head), in the Scene panel's font.
        inline void Text(const Vec3& at, const std::string& text, const Color& colour = Color(), float seconds = 0.f)
        {
            if (!detail::g_api)
                return;
            const float a[3] = { at.x, at.y, at.z }, c[3] = { colour.r, colour.g, colour.b };
            detail::g_api->debugText(detail::g_api->engine, a, text.c_str(), c, seconds);
        }
    }
}
