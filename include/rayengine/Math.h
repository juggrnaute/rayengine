// RayEngine - the small math types gameplay code uses: positions and directions (Vec3), rotations
// (Quat) and colours (Color). Y is up; an object faces +Z (a camera looks along it, a light shines
// along it, an imported character faces it), so its right is -X and its left +X (the world is
// right-handed, as Blender and glTF files are); distances are in metres, angles in degrees unless
// a name says radians.
#pragma once

#include <cmath>

namespace ray
{
    // Two numbers: a mouse movement in pixels, a point on the screen.
    struct Vec2
    {
        // Across: to the right (the mouse's movement in pixels, a stick's push).
        float x = 0.f;
        // The other way: down the screen for the mouse's movement (pixels), up (pushed away) for a
        // stick and Input::Move.
        float y = 0.f;
    };

    // Three numbers: a position or a direction in metres, or a scale.
    struct Vec3
    {
        // Along X (metres): the left of an unturned object, the right of the screen as the editor's
        // camera first looks (towards -Z, at things' fronts).
        float x = 0.f;
        // Up (metres).
        float y = 0.f;
        // Along Z (metres): the way an unturned object faces.
        float z = 0.f;

        // The sum, difference, scaled and negated vectors.
        constexpr Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
        // (See operator+.)
        constexpr Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
        // (See operator+.)
        constexpr Vec3 operator*(float s) const { return { x * s, y * s, z * s }; }
        // (See operator+.)
        constexpr Vec3 operator-() const { return { -x, -y, -z }; }
        // Adds to this vector.
        constexpr Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
        // Subtracts from this vector.
        constexpr Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
        // Scales this vector.
        constexpr Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
        // Its length (metres).
        float Length() const { return std::sqrt(x * x + y * y + z * z); }
        // The same direction with length 1 (zero stays zero).
        Vec3 Normalized() const { const float l = Length(); return l > 0.f ? *this * (1.f / l) : Vec3{}; }

        // Straight up, (0, 1, 0).
        static constexpr Vec3 Up() { return { 0.f, 1.f, 0.f }; }
        // An unturned object's right, (-1, 0, 0) (its left is +X: the world is right-handed).
        static constexpr Vec3 Right() { return { -1.f, 0.f, 0.f }; }
        // The way an unturned object faces, a camera looks and a light shines, (0, 0, 1).
        static constexpr Vec3 Forward() { return { 0.f, 0.f, 1.f }; }
    };

    // A number times a vector.
    constexpr Vec3 operator*(float s, const Vec3& v) { return v * s; }
    // The dot product: how much two directions agree (1 the same, 0 at right angles, -1 opposite, for length-1 vectors).
    constexpr float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    // The cross product: a direction at right angles to both.
    constexpr Vec3 Cross(const Vec3& a, const Vec3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    // Part way from `a` to `b`: `t` 0 is a, 1 is b.
    constexpr Vec3 Lerp(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }
    // How far apart two points are (metres).
    inline float Distance(const Vec3& a, const Vec3& b) { return (b - a).Length(); }
    // The angle between two directions, 0 to 180 degrees (0 if either is zero).
    inline float Angle(const Vec3& a, const Vec3& b)
    {
        const float lengths = a.Length() * b.Length();
        if (lengths <= 0.f)
            return 0.f;
        const float c = Dot(a, b) / lengths;
        return std::acos(c < -1.f ? -1.f : c > 1.f ? 1.f : c) * 57.2957795f;
    }
    // `from` moved towards `to` by at most `maxDistance`, never past it: a step each frame,
    // `pos = ray::MoveTowards(pos, target, speed * ray::Time::Delta())`.
    inline Vec3 MoveTowards(const Vec3& from, const Vec3& to, float maxDistance)
    {
        const Vec3 d = to - from;
        const float length = d.Length();
        return length <= maxDistance || length <= 0.f ? to : from + d * (maxDistance / length);
    }

    // `value` kept between `low` and `high`.
    constexpr float Clamp(float value, float low, float high) { return value < low ? low : value > high ? high : value; }
    // The same, for whole numbers.
    constexpr int Clamp(int value, int low, int high) { return value < low ? low : value > high ? high : value; }
    // `value` kept between 0 and 1.
    constexpr float Clamp01(float value) { return Clamp(value, 0.f, 1.f); }
    // Part way from `a` to `b`: `t` 0 is a, 1 is b (not kept between them: 2 is past b).
    constexpr float Lerp(float a, float b, float t) { return a + (b - a) * t; }
    // Where `value` is between `a` and `b`: 0 at a, 1 at b (the reverse of Lerp; 0 if they're equal).
    constexpr float InverseLerp(float a, float b, float value) { return a == b ? 0.f : (value - a) / (b - a); }
    // `from` moved towards `to` by at most `maxStep`, never past it.
    constexpr float MoveTowards(float from, float to, float maxStep)
    {
        return to - from > maxStep ? from + maxStep : from - to > maxStep ? from - maxStep : to;
    }
    // A smooth step from 0 to 1 as `t` goes from 0 to 1 (eases in and out; kept between 0 and 1).
    constexpr float SmoothStep(float t)
    {
        const float c = Clamp01(t);
        return c * c * (3.f - 2.f * c);
    }

    // A rotation. Make one with AxisAngle or Euler rather than setting its numbers; combine two with
    // `*` (the right one first, then the left one).
    struct Quat
    {
        // The rotation's numbers (a unit quaternion; w first, as the engine stores it).
        float w = 1.f;
        // (See w.)
        float x = 0.f;
        // (See w.)
        float y = 0.f;
        // (See w.)
        float z = 0.f;

        // No rotation.
        static constexpr Quat Identity() { return {}; }
        // A turn of `degrees` around `axis` (any length but zero), counter-clockwise looking down the axis.
        static Quat AxisAngle(const Vec3& axis, float degrees)
        {
            const Vec3 a = axis.Normalized();
            const float half = degrees * 0.00872664626f;   // (pi / 360)
            const float s = std::sin(half);
            return { std::cos(half), a.x * s, a.y * s, a.z * s };
        }
        // From angles in degrees, as the Inspector shows them: turned around Z, then X, then Y.
        static Quat Euler(const Vec3& degrees)
        {
            // (About the axes themselves: +X, a positive X tilting the front, +Z, down.)
            return AxisAngle({ 0.f, 1.f, 0.f }, degrees.y) * AxisAngle({ 1.f, 0.f, 0.f }, degrees.x) * AxisAngle({ 0.f, 0.f, 1.f }, degrees.z);
        }
        // This rotation after `o` (o first).
        constexpr Quat operator*(const Quat& o) const
        {
            return { w * o.w - x * o.x - y * o.y - z * o.z, w * o.x + x * o.w + y * o.z - z * o.y,
                w * o.y - x * o.z + y * o.w + z * o.x, w * o.z + x * o.y - y * o.x + z * o.w };
        }
        // A vector turned by this rotation.
        constexpr Vec3 Rotate(const Vec3& v) const
        {
            const Vec3 q{ x, y, z };
            const Vec3 t = Cross(q, v) * 2.f;
            return v + t * w + Cross(q, t);
        }
        // The rotation back: `q.Inverse() * q` is no rotation.
        constexpr Quat Inverse() const { return { w, -x, -y, -z }; }

        // (The turn built from its three axes, then made a quaternion by Shoemake's method: K. Shoemake,
        // "Animating Rotation with Quaternion Curves", SIGGRAPH 1985; the same paper's Slerp below.)
        // Facing `forward` (its +Z turned to it), its top towards `up`: an object made to look at a point,
        // `transform.rotation = ray::Quat::LookRotation(target - transform.position)`. Straight up or down
        // works too (another up is chosen). No rotation if `forward` is zero.
        static Quat LookRotation(const Vec3& forward, const Vec3& up = Vec3::Up())
        {
            const Vec3 z = forward.Normalized();
            if (z.Length() <= 0.f)
                return {};
            Vec3 x = Cross(up, z);
            if (x.Length() < 1e-5f)   // (looking along `up`: another up)
                x = Cross(std::fabs(z.z) < 0.9f ? Vec3::Forward() : Vec3{ 1.f, 0.f, 0.f }, z);
            x = x.Normalized();
            const Vec3 y = Cross(z, x);
            // (The turn whose columns are x, y and z.)
            const float trace = x.x + y.y + z.z;
            Quat q;
            if (trace > 0.f)
            {
                const float s = std::sqrt(trace + 1.f) * 2.f;
                q = { 0.25f * s, (y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s };
            }
            else if (x.x > y.y && x.x > z.z)
            {
                const float s = std::sqrt(1.f + x.x - y.y - z.z) * 2.f;
                q = { (y.z - z.y) / s, 0.25f * s, (y.x + x.y) / s, (z.x + x.z) / s };
            }
            else if (y.y > z.z)
            {
                const float s = std::sqrt(1.f + y.y - x.x - z.z) * 2.f;
                q = { (z.x - x.z) / s, (y.x + x.y) / s, 0.25f * s, (z.y + y.z) / s };
            }
            else
            {
                const float s = std::sqrt(1.f + z.z - x.x - y.y) * 2.f;
                q = { (x.y - y.x) / s, (z.x + x.z) / s, (z.y + y.z) / s, 0.25f * s };
            }
            return q;
        }

        // Part way from `a` to `b` along the shortest turn: `t` 0 is a, 1 is b (a smooth turn towards a
        // goal each frame: `Slerp(now, goal, 5.f * ray::Time::Delta())`).
        static Quat Slerp(const Quat& a, const Quat& b, float t)
        {
            float d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
            Quat to = b;
            if (d < 0.f)   // (the other way round is shorter)
            {
                d = -d;
                to = { -b.w, -b.x, -b.y, -b.z };
            }
            float wa = 1.f - t, wb = t;
            if (d < 0.9995f)
            {
                const float angle = std::acos(d);
                const float s = std::sin(angle);
                wa = std::sin((1.f - t) * angle) / s;
                wb = std::sin(t * angle) / s;
            }
            Quat q{ a.w * wa + to.w * wb, a.x * wa + to.x * wb, a.y * wa + to.y * wb, a.z * wa + to.z * wb };
            const float length = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
            return length > 0.f ? Quat{ q.w / length, q.x / length, q.y / length, q.z / length } : a;
        }
        // The angle between two rotations, 0 to 180 degrees.
        static float Angle(const Quat& a, const Quat& b)
        {
            const float d = std::fabs(a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z);
            return 2.f * std::acos(d > 1.f ? 1.f : d) * 57.2957795f;
        }
        // `from` turned towards `to` by at most `maxDegrees`, never past it (a turret turning at a set speed).
        static Quat RotateTowards(const Quat& from, const Quat& to, float maxDegrees)
        {
            const float angle = Angle(from, to);
            return angle <= maxDegrees || angle <= 0.f ? to : Slerp(from, to, maxDegrees / angle);
        }
    };

    // A colour, linear (not the sRGB numbers a colour picker shows), each part usually 0 to 1.
    struct Color
    {
        // Red.
        float r = 1.f;
        // Green.
        float g = 1.f;
        // Blue.
        float b = 1.f;
    };
}
