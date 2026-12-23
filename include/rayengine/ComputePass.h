// RayEngine - a Compute Pass while playing: GPU work of the project's own (the shader guide's "Compute
// shaders") that the game's code steers, setting its shader's settings (where the player stepped in the
// water), and reads: what its kernels wrote into a texture or a buffer, a few frames later (how high the
// water is under a boat). Get it as any component: `self.Get<ray::ComputePass>()`, or a system's
// `const ray::ComputePass&` parameter; the object needs a Compute Pass component in the Inspector.
#pragma once

#include "rayengine/EngineComponents.generated.h"
#include "rayengine/Math.h"
#include "rayengine/detail/Api.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace ray
{
    // What a Compute Pass wrote into one of its textures or buffers, as ComputePass::ReadBack gives it. Use
    // it as a true or false: false while nothing has arrived. Good for this frame only: ask again each
    // frame rather than keeping it.
    struct ComputeRead
    {
        // How many texels across (a buffer: how many elements).
        int width = 0;
        // How many texels down (a buffer: 1).
        int height = 0;
        // How many numbers each texel or element holds, 1 to 4 (rg16f: 2, a float3 buffer: 3).
        int channels = 0;

        // Whether something has arrived.
        explicit operator bool() const { return m_data != nullptr; }

        // The number at texel `x`, `y` (a buffer: element `x`), `channel` 0 to 3 (red, green, blue, alpha; or
        // x, y, z, w). 0 outside it.
        float At(int x, int y = 0, int channel = 0) const
        {
            if (!Inside(x, y, channel))
                return 0.f;
            switch (m_kind)
            {
            case detail::kComputeFloat: return Load<float>(x, y, channel);
            case detail::kComputeHalf: return FromHalf(Load<uint16_t>(x, y, channel));
            case detail::kComputeByte: return float(Load<uint8_t>(x, y, channel)) / 255.f;
            case detail::kComputeUint: return float(Load<uint32_t>(x, y, channel));
            default: return float(Load<int32_t>(x, y, channel));
            }
        }

        // As At, for whole numbers (an r32ui texture, a uint or int buffer: a count, a score), exactly; a
        // texture or buffer of other numbers gives them rounded down.
        int64_t WholeAt(int x, int y = 0, int channel = 0) const
        {
            if (!Inside(x, y, channel))
                return 0;
            if (m_kind == detail::kComputeUint)
                return int64_t(Load<uint32_t>(x, y, channel));
            if (m_kind == detail::kComputeInt)
                return int64_t(Load<int32_t>(x, y, channel));
            const float value = std::floor(At(x, y, channel));
            return value > -9.0e18f && value < 9.0e18f ? int64_t(value) : 0;
        }

        // The texture at `uv` (0, 0 its first texel's corner to 1, 1 its last's), smoothed between its
        // texels; past the edges, the edge's.
        float Sample(const Vec2& uv, int channel = 0) const
        {
            if (!m_data || !std::isfinite(uv.x) || !std::isfinite(uv.y))
                return 0.f;
            const float x = Clamp(uv.x, 0.f, 1.f) * float(width) - 0.5f, y = Clamp(uv.y, 0.f, 1.f) * float(height) - 0.5f;
            const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
            const float tx = x - float(x0), ty = y - float(y0);
            const int left = Clamp(x0, 0, width - 1), right = Clamp(x0 + 1, 0, width - 1);
            const int top = Clamp(y0, 0, height - 1), bottom = Clamp(y0 + 1, 0, height - 1);
            return Lerp(Lerp(At(left, top, channel), At(right, top, channel), tx), Lerp(At(left, bottom, channel), At(right, bottom, channel), tx), ty);
        }

    private:
        friend struct ComputePass;
        bool Inside(int x, int y, int channel) const
        {
            return m_data && x >= 0 && y >= 0 && channel >= 0 && x < width && y < height && channel < channels;
        }
        template <typename T> T Load(int x, int y, int channel) const
        {
            T value;
            const size_t index = (size_t(y) * size_t(width) + size_t(x)) * size_t(channels) + size_t(channel);
            std::memcpy(&value, static_cast<const uint8_t*>(m_data) + index * sizeof(T), sizeof(T));
            return value;
        }
        static float FromHalf(uint16_t half)
        {
            const int exponent = (half >> 10) & 31, fraction = half & 1023;
            const float sign = (half & 0x8000) ? -1.f : 1.f;
            if (exponent == 31)
                return fraction ? 0.f : sign * 65504.f;   // (not a number: 0; infinite: the largest there is)
            return sign * (exponent == 0 ? std::ldexp(float(fraction), -24) : std::ldexp(float(1024 + fraction), exponent - 25));
        }
        const void* m_data = nullptr;
        uint32_t m_kind = 0;
    };

    // A Compute Pass component: `enabled` and `when` are fields, and these calls set its shader's settings,
    // start it afresh, and read back what it wrote.
    struct ComputePass : detail::ComputePassFields
    {
        // Sets a number setting of its shader (a `[Property] float`), by the name the shader gives it: the
        // kernels see it this frame. Kept within the setting's range, if it has one. False (the Console says
        // why, once) if the shader has no such setting. Lasts until Stop.
        bool SetValue(const char* property, float value) const { return Setting(property, &value, 1); }
        // That setting's value now (0 if there's no such setting).
        float Value(const char* property) const
        {
            float value = 0.f;
            return Setting(property, &value, 0) ? value : 0.f;
        }
        // Sets a colour setting of its shader (a `[Property] color`), linear. False if it has no such
        // setting. Lasts until Stop.
        bool SetColor(const char* property, const Color& colour) const
        {
            float rgb[3] = { colour.r, colour.g, colour.b };
            return rayObject != 0 && detail::g_api && detail::g_api->shaderColour(detail::g_api->engine, rayObject, "ComputePass", property, rgb, 1) != 0;
        }

        // Puts `count` elements at the start of its shader's buffer `buffer` (a [Buffer] line) before its
        // kernels run this frame: a list for them to work through (rays to trace, places to paint). T is
        // plain values, as many bytes as the buffer's element: float for `float`, ray::Vec3 for `float3`, a
        // struct of a ray::Vec3 and a uint32_t for `uint4`. The rest of the buffer stays as it was, and
        // calling it again the same frame replaces what the first call put. False (the Console says why,
        // once) if there's no such buffer or they don't fit.
        template <typename T> bool Write(const char* buffer, const T* elements, int count) const
        {
            static_assert(std::is_trivially_copyable_v<T>, "ComputePass::Write: elements of plain values only (numbers, ray::Vec3, structs of them)");
            return rayObject != 0 && detail::g_api && count >= 0
                && detail::g_api->computeWrite(detail::g_api->engine, rayObject, buffer, elements, uint32_t(count), uint32_t(sizeof(T))) != 0;
        }
        // The same, all of a std::vector.
        template <typename T> bool Write(const char* buffer, const std::vector<T>& elements) const
        {
            return Write(buffer, elements.data(), int(elements.size()));
        }

        // Starts it afresh, before its kernels next run: its textures and buffers cleared to zero, its
        // `once` kernels run again. (Play and Stop do this to every pass. Setting its values while playing
        // doesn't: what it made carries on.)
        void Restart() const
        {
            if (rayObject != 0 && detail::g_api)
                detail::g_api->computeRestart(detail::g_api->engine, rayObject);
        }

        // What its kernels wrote into the texture or buffer named `resource` in its shader. Reading takes a
        // few frames, so the picture never waits for it: the first calls give nothing (test the result),
        // and later ones the newest that has arrived, usually two or three frames old. Call it every
        // frame you want it: each call asks for the next. Costs a copy of the whole resource (256 x 256
        // of rg16f: 256 KB); at most 16 MB. To read a few numbers out of a big one, have a kernel gather
        // them into a small buffer and read that.
        ComputeRead ReadBack(const char* resource) const
        {
            ComputeRead read;
            detail::ComputeReadData data;
            if (rayObject == 0 || !detail::g_api || !detail::g_api->computeRead(detail::g_api->engine, rayObject, resource, &data))
                return read;
            read.m_data = data.data;
            read.m_kind = data.kind;
            read.width = int(data.width);
            read.height = int(data.height);
            read.channels = int(data.channels);
            return read;
        }

    private:
        bool Setting(const char* property, float* value, int write) const
        {
            return rayObject != 0 && detail::g_api && detail::g_api->shaderValue(detail::g_api->engine, rayObject, "ComputePass", property, value, write) != 0;
        }
    };
    // (The engine's: what ComputePass is, for Get<ComputePass>, and that it is its fields' size.)
    inline detail::ComponentDesc* RayComponentDesc(ComputePass*) { return &detail::ComputePassFields_rayDesc; }
    // (Checked: nothing added to its fields but calls.)
    static_assert(sizeof(ComputePass) == sizeof(detail::ComputePassFields), "a Compute Pass is its fields, and calls");
}
